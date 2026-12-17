// The cfgmgr32 implementation of ICfgMgr (plan/features/0047 A2, ADR-0370). Windows only.
// Buffers are std::vector<wchar_t> sized by the *_Size calls; PVOID parameters take .data()
// implicitly (no reinterpret_cast). Present devices only (CM_GETIDLIST_FILTER_PRESENT).

#include <windows.h>
// <windows.h> must come first: <cfgmgr32.h> needs its types. This comment ends the include block,
// so clang-format (IncludeBlocks: Regroup) does not sort it below.
#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "usb_probe_cfgmgr.h"

#include <QString>

#include <cfgmgr32.h>
#include <cstddef>
#include <expected>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hwio::diag {

namespace {

// Bound on the wide-character device ID list (a few hundred USB devices).
constexpr ULONG maxIdListChars = 1024U * 1024U;

std::string toUtf8(const wchar_t* text) { return QString::fromWCharArray(text).toStdString(); }

std::wstring toWide(const std::string& text) { return QString::fromStdString(text).toStdWString(); }

std::optional<DEVINST> locate(const std::string& id) {
    std::wstring wide = toWide(id);
    DEVINST devInst = 0;
    if (CM_Locate_DevNodeW(&devInst, wide.data(), CM_LOCATE_DEVNODE_NORMAL) != CR_SUCCESS) {
        return std::nullopt;
    }
    return devInst;
}

class CfgMgr32 final : public ICfgMgr {
public:
    [[nodiscard]] Result<std::vector<std::string>> presentUsbDeviceIds() override {
        static constexpr std::wstring_view enumerator = L"USB";
        const std::wstring filter(enumerator);
        const ULONG flags = CM_GETIDLIST_FILTER_ENUMERATOR | CM_GETIDLIST_FILTER_PRESENT;
        // The list can grow between the two calls: retry a few times on CR_BUFFER_SMALL.
        for (int attempt = 0; attempt < 3; ++attempt) {
            ULONG size = 0;
            CONFIGRET result = CM_Get_Device_ID_List_SizeW(&size, filter.c_str(), flags);
            if (result != CR_SUCCESS) {
                return std::unexpected(
                    makeError(ErrorCode::IoReadFailed,
                              std::format("CM_Get_Device_ID_List_SizeW failed ({})", result)));
            }
            if (size > maxIdListChars) {
                size = maxIdListChars;
            }
            std::vector<wchar_t> buffer(static_cast<std::size_t>(size) + 1, L'\0');
            result = CM_Get_Device_ID_ListW(filter.c_str(), buffer.data(), size, flags);
            if (result == CR_BUFFER_SMALL) {
                continue;
            }
            if (result != CR_SUCCESS) {
                return std::unexpected(
                    makeError(ErrorCode::IoReadFailed,
                              std::format("CM_Get_Device_ID_ListW failed ({})", result)));
            }
            // A sequence of NUL-terminated strings ending with an empty one.
            std::vector<std::string> ids;
            std::size_t at = 0;
            while (at < buffer.size() && buffer[at] != L'\0') {
                const std::wstring_view one(&buffer[at]);
                ids.push_back(
                    QString::fromWCharArray(one.data(), static_cast<qsizetype>(one.size()))
                        .toStdString());
                at += one.size() + 1;
            }
            return ids;
        }
        return std::unexpected(makeError(ErrorCode::IoReadFailed,
                                         "CM_Get_Device_ID_ListW: the device list kept changing"));
    }

    [[nodiscard]] std::optional<CfgMgrNodeStatus> status(const std::string& id) override {
        const auto devInst = locate(id);
        if (!devInst) {
            return std::nullopt;
        }
        ULONG status = 0;
        ULONG problem = 0;
        if (CM_Get_DevNode_Status(&status, &problem, *devInst, 0) != CR_SUCCESS) {
            return std::nullopt;
        }
        return CfgMgrNodeStatus{.started = (status & DN_STARTED) != 0,
                                .problem = (status & DN_HAS_PROBLEM) != 0 ? problem : 0};
    }

    [[nodiscard]] std::optional<std::string> service(const std::string& id) override {
        const auto devInst = locate(id);
        if (!devInst) {
            return std::nullopt;
        }
        std::vector<wchar_t> buffer(256, L'\0');
        ULONG length = static_cast<ULONG>(buffer.size() * sizeof(wchar_t));
        ULONG type = 0;
        if (CM_Get_DevNode_Registry_PropertyW(*devInst, CM_DRP_SERVICE, &type, buffer.data(),
                                              &length, 0) != CR_SUCCESS ||
            type != REG_SZ) {
            return std::nullopt;
        }
        buffer.back() = L'\0';
        std::string name = toUtf8(buffer.data());
        if (name.empty()) {
            return std::nullopt;
        }
        return name;
    }

    [[nodiscard]] std::optional<std::string> parentId(const std::string& id) override {
        const auto devInst = locate(id);
        if (!devInst) {
            return std::nullopt;
        }
        DEVINST parent = 0;
        if (CM_Get_Parent(&parent, *devInst, 0) != CR_SUCCESS) {
            return std::nullopt;
        }
        std::vector<wchar_t> buffer(MAX_DEVICE_ID_LEN + 1, L'\0');
        if (CM_Get_Device_IDW(parent, buffer.data(), static_cast<ULONG>(buffer.size() - 1), 0) !=
            CR_SUCCESS) {
            return std::nullopt;
        }
        return toUtf8(buffer.data());
    }
};

} // namespace

std::unique_ptr<ICfgMgr> platformCfgMgr() { return std::make_unique<CfgMgr32>(); }

} // namespace hwio::diag
