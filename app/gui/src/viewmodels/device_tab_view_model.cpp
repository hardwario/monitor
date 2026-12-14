#include "viewmodels/device_tab_view_model.h"

#include "gui_log.h"
#include "hwio/core/error.h"
#include "hwio/core/json.h"
#include "hwio/core/localized_text.h"
#include "hwio/core/result.h"
#include "hwio/core/version.h"
#include "hwio/device/ble_session.h"
#include "hwio/device/console_line.h"
#include "hwio/device/console_log.h"
#include "hwio/device/console_session.h"
#include "hwio/device/device_info.h"
#include "hwio/device/device_info_watcher.h"
#include "hwio/device/device_session.h"
#include "hwio/device/profile.h"
#include "hwio/device/session_events.h"
#include "hwio/device/session_registry.h"
#include "hwio/device/shell_query.h"
#include "hwio/hw/ble/types.h"
#include "hwio/hw/jlink/library_locator.h"
#include "hwio/hw/nrfutil/nrfutil.h"
#include "hwio/remote/remote_console_session.h"
#include "hwio/remote/session_code.h"
#include "hwio/sticker/proto/messages.h"
#include "settings_store.h"
#include "viewmodels/ble_picker_view_model.h"
#include "viewmodels/connection_view_model.h"
#include "viewmodels/error_info.h"
#include "viewmodels/nfc_picker_view_model.h"
#include "viewmodels/page_registry.h"
#include "viewmodels/probe_picker_view_model.h"
#include "viewmodels/remote_join_view_model.h"
#include "viewmodels/remote_share_view_model.h"
#include "viewmodels/sticker/sticker_tools_view_model.h"
#include "viewmodels/sticker_config_view_model.h"
#include "viewmodels/sticker_tab_view_model.h"
#include "wizard/wizard.h"
#include "wizard/wizard_registry.h"
#include "wizard/wizard_view_model.h"
#include "workers/ble_service.h"

#include <QDesktopServices>
#include <QLatin1String>
#include <QLoggingCategory>
#include <QMetaObject>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringLiteral>
#include <QUrl>
#include <QVariantMap>
#include <QtContainerFwd>
#include <QtCore/qnamespace.h>
#include <QtTranslation>
#include <QtTypes>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <initializer_list>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace hwio::gui {

namespace {

// Plan 0036: the probe is reserved for a J-Link firmware update.
bool probeReserved(const device::SessionRegistry* registry, std::uint32_t serial) {
    return registry != nullptr && registry->reserved(serial);
}

const QString lastTransportKey = QStringLiteral("ui/lastTransport");

// Plan 0052: the registry of a tab built without one (tests): no wizard is registered.
const WizardRegistry& emptyWizardRegistry() {
    static const WizardRegistry registry;
    return registry;
}

} // namespace

DeviceTabViewModel::DeviceTabViewModel(TabContext context, QObject* parent)
    : QObject(parent), m_context(std::move(context)),
      m_consoleLog(std::make_shared<device::ConsoleLog>()) {
    // 0021 (ADR-0175): silent shell queries of this tab; none while a page is busy. Qt parent
    // ownership: this tab (created first, so the pages can use it).
    m_queries = new device::ShellQueryQueue( // NOLINT(cppcoreguidelines-owning-memory)
        [this] { return isBusy(); }, this);
    const auto profiles = device::ProfileRegistry::all();
    if (!profiles.empty()) {
        m_profile = profiles.front();
        if (!m_profile->targets.empty()) {
            m_targetId = toQString(m_profile->targets.front().id);
        }
    }

    // Qt parent ownership: the picker and the connection view model are children of this tab.
    m_picker = new ProbePickerViewModel( // NOLINT(cppcoreguidelines-owning-memory)
        m_context.scanner,
        [this](std::uint32_t serial) {
            return m_context.tabUsingProbe ? m_context.tabUsingProbe(serial, this) : -1;
        },
        this);
    // Plan 0036 (ADR-0257): a probe reserved for a firmware update shows "Updating firmware…".
    m_picker->setReservedCheck(
        [this](std::uint32_t serial) { return probeReserved(m_context.registry, serial); });
    connect(m_picker, &ProbePickerViewModel::tabActivationRequested, this,
            &DeviceTabViewModel::tabActivationRequested);
    connect(m_picker, &ProbePickerViewModel::connectRequested, this,
            [this](std::uint32_t serial, const QString& product, const QString& profileId,
                   const QString& targetId) {
                if (configure(profileId, targetId, serial, product)) {
                    connectDevice();
                }
            });
    createBlePicker();
    createNfc();
    restoreLastTransport();
    m_connection = new ConnectionViewModel( // NOLINT(cppcoreguidelines-owning-memory)
        this, m_context.settings);
    // A dismissed error clears the tab's red dot too (S10).
    connect(m_connection, &ConnectionViewModel::errorChanged, this,
            &DeviceTabViewModel::updateState);
    // Plan 0044: sharing this console / the joiner state (children, Qt parent ownership).
    m_remoteShare = new RemoteShareViewModel(this); // NOLINT(cppcoreguidelines-owning-memory)
    m_remoteJoin = new RemoteJoinViewModel(this);   // NOLINT(cppcoreguidelines-owning-memory)
    // ADR-0429: the device bar's Leave session / Join again follows the join state and a running
    // remote operation.
    connect(m_remoteJoin, &RemoteJoinViewModel::changed, m_connection,
            &ConnectionViewModel::stateChanged);
    connect(m_remoteJoin, &RemoteJoinViewModel::operationChanged, m_connection,
            &ConnectionViewModel::stateChanged);
    createWizard();
    createPageViewModels();
    // Plan 0078: jlinkAvailable follows the transport and the device choice.
    connect(this, &DeviceTabViewModel::transportChanged, this,
            &DeviceTabViewModel::jlinkAvailableChanged);
    connect(this, &DeviceTabViewModel::configurationChanged, this,
            &DeviceTabViewModel::jlinkAvailableChanged);
}

bool DeviceTabViewModel::jlinkEnabled() const {
    return !m_context.jlinkEnabled || m_context.jlinkEnabled();
}

QString DeviceTabViewModel::defaultLocalTransport() const {
    if (jlinkEnabled()) {
        return jlinkTransport();
    }
    if (m_context.ble != nullptr) {
        return bleTransport();
    }
    if (m_context.nfc != nullptr) {
        return nfcTransport();
    }
    return jlinkTransport(); // D16: Choose device shows the empty state with [Turn on J-Link]
}

bool DeviceTabViewModel::jlinkAvailable() const {
    // D17: a J-Link tab keeps its J-Link items while J-Link use is off (R1: also the choosing tab
    // of "Update firmware over J-Link…").
    return jlinkEnabled() || (m_transport == jlinkTransport() && (!m_choosing || m_jlinkKept));
}

void DeviceTabViewModel::onJLinkUseChanged() {
    if (!jlinkEnabled() && m_choosing && m_transport == jlinkTransport() && !m_jlinkKept) {
        showDefaultLocalTransport();
    }
    jlinkAvailableChanged(); // signal (the J-Link view, the rail)
    ensureAvailablePage();
}

void DeviceTabViewModel::showDefaultLocalTransport() {
    if (!m_choosing) {
        return;
    }
    m_jlinkKept = false;
    const QString transport = defaultLocalTransport();
    if (transport != m_transport) {
        m_transport = transport; // not stored as ui/lastTransport
        transportChanged();      // signal
    }
    jlinkAvailableChanged(); // signal
}

// ADR-0081: a new tab opens in the last transport (plan 0042: also NFC; plan 0078: not J-Link
// while J-Link use is off).
void DeviceTabViewModel::restoreLastTransport() {
    m_transport = defaultLocalTransport();
    if (m_context.settings == nullptr || !m_context.settings->isRegistered(lastTransportKey)) {
        return;
    }
    const QString last = m_context.settings->value(lastTransportKey).toString();
    if (last == bleTransport() && m_context.ble != nullptr) {
        m_transport = bleTransport();
    } else if (last == nfcTransport() && m_context.nfc != nullptr) {
        m_transport = nfcTransport();
    }
}

void DeviceTabViewModel::createPageViewModels() {
    if (m_context.pages == nullptr) {
        return;
    }
    for (const PageDescriptor& page : m_context.pages->pages()) {
        if (page.global) {
            continue;
        }
        QObject* viewModel = page.createViewModel ? page.createViewModel(this) : nullptr;
        if (viewModel != nullptr && viewModel->parent() == nullptr) {
            viewModel->setParent(this); // Qt parent ownership (contract: parent = tab)
        }
        m_pageViewModels.append(viewModel);
        m_pageIds.append(page.id);
        if (m_currentPage.isEmpty()) {
            m_currentPage = page.id;
        }
    }
}

// Plan 0012: the Bluetooth view of the Choose-device page (a child, Qt parent ownership).
void DeviceTabViewModel::createBlePicker() {
    m_blePicker = new BlePickerViewModel( // NOLINT(cppcoreguidelines-owning-memory)
        m_context.ble,
        BlePickerViewModel::Hooks{
            .tabUsingDevice =
                [this](const QString& id) {
                    return m_context.tabUsingBleDevice ? m_context.tabUsingBleDevice(id, this) : -1;
                },
            .otherProgram =
                [this](const QString& id) {
                    return m_context.bleOtherProgram ? m_context.bleOtherProgram(id) : QString();
                },
            .now = {},
            .openUrl = [this](const QUrl& url) { openExternalUrl(url); },
            .devices = {}},
        this);
    connect(m_blePicker, &BlePickerViewModel::tabActivationRequested, this,
            &DeviceTabViewModel::tabActivationRequested);
    connect(m_blePicker, &BlePickerViewModel::connectRequested, this,
            [this](const QString& id, const QString& name, const QString& profileId) {
                if (configureBle(profileId, id, name)) {
                    connectDevice();
                }
            });
}

// Plan 0042: the NFC view of the Choose-device page and the tab's STICKER (children, Qt parent
// ownership).
void DeviceTabViewModel::createNfc() {
    m_nfcPicker = new NfcPickerViewModel( // NOLINT(cppcoreguidelines-owning-memory)
        m_context.nfc,
        NfcPickerViewModel::Hooks{.tabUsingReader =
                                      [this](const QString& reader) {
                                          return m_context.tabUsingNfcReader
                                                     ? m_context.tabUsingNfcReader(reader, this)
                                                     : -1;
                                      }},
        this);
    connect(m_nfcPicker, &NfcPickerViewModel::tabActivationRequested, this,
            &DeviceTabViewModel::tabActivationRequested);
    m_sticker = new StickerTabViewModel( // NOLINT(cppcoreguidelines-owning-memory)
        StickerTabViewModel::Hooks{
            .registry = m_context.registry,
            .nfc = m_context.nfc,
            .keys = m_context.stickers,
            .identified =
                [this](const sticker::proto::BasicInfo& basic) { onStickerIdentified(basic); },
            .openFailed =
                [this](const Error& error) {
                    if (m_choosing) {
                        m_nfcPicker->setReading(false);
                        m_nfcPicker->setReadError(ErrorInfo(error));
                    }
                },
            .tagWait = std::chrono::milliseconds(25000),
            // ADR-0459: the automatic re-read never takes a reader another tab reads on.
            .readerBusy =
                [this](const QString& reader) {
                    return m_context.tabUsingNfcReader &&
                           m_context.tabUsingNfcReader(reader, this) >= 0;
                },
            // Plan 0043 (merge 2026-12-02): a batch scan or the raw console holds the reader.
            .readerHeld =
                [this](const QString& reader) {
                    return m_context.nfcReaderHeld ? m_context.nfcReaderHeld(reader)
                                                   : holdsNfcReader(reader);
                },
            .watch = true,
            .keysRefused = {},
            .noKeys = {}},
        this);
    connect(m_nfcPicker, &NfcPickerViewModel::readRequested, this, [this](const QString& reader) {
        if (!m_choosing || !isNfc()) {
            return;
        }
        m_nfcPicker->setReading(true);
        if (!m_sticker->openOn(reader)) {
            m_nfcPicker->setReading(false);
        }
    });
    connect(m_sticker, &StickerTabViewModel::changed, this, [this] {
        if (isNfc() && !m_choosing) {
            titleChanged(); // signal: the name may come later (key file)
            updateState();
        }
    });
}

void DeviceTabViewModel::onStickerIdentified(const sticker::proto::BasicInfo& basic) {
    if (m_choosing) {
        m_nfcPicker->setReading(false);
    }
    // This tab's STICKER (read again after it was away).
    if (!m_choosing && isNfc() && m_sticker->serial() == basic.serialNumber) {
        m_sticker->accept(basic);
        return;
    }
    // ADR-0348: placing a STICKER opens or focuses the tab of its serial.
    DeviceTabViewModel* other =
        m_context.stickerTab ? m_context.stickerTab(basic.serialNumber, this) : nullptr;
    if (other == nullptr && (m_choosing || !isNfc() || !m_sticker->serial())) {
        qCInfo(lcGui) << "Tab: STICKER" << basic.serialNumber;
        if (configureNfc(m_sticker->reader())) {
            m_sticker->accept(basic);
        } else {
            m_sticker->reset();
        }
        return;
    }
    if (other == nullptr && m_context.newStickerTab) {
        // Plan 0042: "a second STICKER placed later opens another tab".
        other = m_context.newStickerTab();
    }
    if (other == nullptr) {
        showToast(tr("Another STICKER is on the reader. Close a tab to open it."));
        m_sticker->cancelOperations();
        return;
    }
    qCInfo(lcGui) << "Tab: STICKER" << basic.serialNumber << "goes to its own tab";
    other->adoptSticker(m_sticker->takeSession(), basic);
    if (m_context.showTab) {
        m_context.showTab(other);
    }
    if (m_choosing) {
        m_nfcPicker->update(); // the reader is used by that tab now
    }
}

void DeviceTabViewModel::updateStickerOverJLink() const {
    const device::DeviceProfile* profile = device::ProfileRegistry::nfcProfile();
    if (profile == nullptr || profile->targets.empty() || !m_context.openJLinkTab) {
        return;
    }
    qCInfo(lcGui) << "Tab: update the STICKER over J-Link";
    m_context.openJLinkTab(toQString(profile->id));
}

bool DeviceTabViewModel::chooseJLinkDevice(const QString& profileId) {
    const device::DeviceProfile* profile = device::ProfileRegistry::find(toStdString(profileId));
    if (!m_choosing || profile == nullptr || profile->targets.empty()) {
        return false;
    }
    m_jlinkKept = true; // plan 0078 (R1): kept while J-Link use is off
    if (m_transport != jlinkTransport()) {
        m_transport = jlinkTransport(); // not stored as ui/lastTransport
        transportChanged();             // signal
    }
    jlinkAvailableChanged(); // signal
    m_picker->setProfileId(profileId);
    return true;
}

void DeviceTabViewModel::adoptSticker(std::unique_ptr<device::StickerSession> session,
                                      const sticker::proto::BasicInfo& basic) {
    if (!session) {
        return;
    }
    if (!configureNfc(toQString(session->key().reader))) {
        return; // the session is closed with it
    }
    m_sticker->adopt(std::move(session), basic);
}

bool DeviceTabViewModel::configureNfc(const QString& reader) {
    const device::DeviceProfile* profile = device::ProfileRegistry::nfcProfile();
    if (reader.isEmpty() || profile == nullptr) {
        qCWarning(lcGui) << "Tab: unknown NFC configuration" << reader;
        return false;
    }
    if (m_session || m_bleSession || m_remoteSession) {
        releaseSession();
    }
    m_profile = profile;
    m_targetId.clear();
    m_serial.reset();
    m_product.clear();
    m_bleId.clear();
    m_bleName.clear();
    if (m_transport != nfcTransport()) {
        m_transport = nfcTransport();
        transportChanged(); // signal
    }
    m_choosing = false;
    m_lastIdentity.reset();
    ensureAvailablePage();
    m_connection->setOpenError(std::nullopt);
    m_picker->setActive(false);
    m_blePicker->setActive(false);
    m_nfcPicker->setActive(false);
    titleChanged();         // signal
    configurationChanged(); // signal
    updateState();
    return true;
}

QString DeviceTabViewModel::firstUsablePage() const {
    for (const QString& pageId : m_pageIds) {
        if (pageAvailable(pageId) && pageDisabledReason(pageId).isEmpty()) {
            return pageId;
        }
    }
    return {};
}

void DeviceTabViewModel::ensureAvailablePage() {
    if (m_currentPage == wizardPageId() ||
        (pageAvailable(m_currentPage) && pageDisabledReason(m_currentPage).isEmpty())) {
        return;
    }
    const QString page = firstUsablePage();
    if (!page.isEmpty() && page != m_currentPage) {
        m_currentPage = page;
        currentPageChanged(); // signal
    }
}

bool DeviceTabViewModel::pageAvailable(const QString& pageId) const {
    if (m_context.pages == nullptr) {
        return m_pageIds.contains(pageId);
    }
    const PageDescriptor* page = m_context.pages->find(pageId);
    if (page != nullptr && page->needsJLink && !jlinkAvailable() && !isRemote()) {
        return false; // plan 0078 (D11, D15, D17): hidden while J-Link use is off
    }
    return page != nullptr && !page->global && PageRegistry::availableFor(*page, m_transport);
}

QString DeviceTabViewModel::pageAt(int number) const {
    int position = 0;
    for (const QString& pageId : m_pageIds) {
        if (pageAvailable(pageId) && ++position == number) {
            return pageId;
        }
    }
    return {};
}

int DeviceTabViewModel::pageNumber(const QString& pageId) const {
    int position = 0;
    for (const QString& id : m_pageIds) {
        if (!pageAvailable(id)) {
            continue;
        }
        ++position;
        if (id == pageId) {
            return position <= 9 ? position : 0;
        }
    }
    return 0;
}

// Plan 0052 (ADR-0386): the tab's wizard (a child, Qt parent ownership).
void DeviceTabViewModel::createWizard() {
    m_wizard = new WizardViewModel( // NOLINT(cppcoreguidelines-owning-memory)
        m_context.wizards != nullptr ? *m_context.wizards : emptyWizardRegistry(), this,
        [this](const QString& text) { copyToClipboard(text); }); // ADR-0202
    connect(m_wizard, &WizardViewModel::openChanged, this,
            &DeviceTabViewModel::onWizardOpenChanged);
}

DeviceTabViewModel::~DeviceTabViewModel() { shutdown(); }

DeviceTabViewModel::State DeviceTabViewModel::state() const { return m_state; }

bool DeviceTabViewModel::hasError() const { return m_hasError; }

QString DeviceTabViewModel::title() const {
    if (!m_choosing && isRemote()) {
        // "CHESTER-M 1234567890 — remote", "Session 482 913 — web Terminal".
        if (m_remoteSession) {
            return m_remoteSession->title();
        }
        const auto code = remote::SessionCode::parse(toStdString(m_remoteCode));
        return tr("Session %1").arg(code ? toQString(code->grouped()) : m_remoteCode);
    }
    const QString name = m_profile != nullptr ? toQString(m_profile->displayName) : QString();
    if (!m_choosing && isNfc()) {
        // Plan 0042: "STICKER · Front door" (the key file's name, else the serial).
        const QString who =
            !m_sticker->name().isEmpty() ? m_sticker->name() : m_sticker->serialText();
        return who.isEmpty() ? name : QStringLiteral("%1 · %2").arg(name, who);
    }
    if (!m_choosing && isBle() && !m_bleId.isEmpty()) {
        // ADR-0081: "CHESTER · CHESTER-ABC123".
        return QStringLiteral("%1 · %2").arg(name, m_bleName.isEmpty() ? m_bleId : m_bleName);
    }
    if (m_choosing || !m_serial) {
        return tr("New device");
    }
    if (m_profile != nullptr && !device::hasConsole(*m_profile)) {
        // Plan 0039: "STM32L0 cat. 3, 64 KiB · 801000001" (the chip is what the tab is about).
        if (const auto* target = device::findTarget(*m_profile, toStdString(m_targetId))) {
            return QStringLiteral("%1 · %2").arg(device::targetDisplayName(*target)).arg(*m_serial);
        }
    }
    return QStringLiteral("%1 %2 · %3").arg(name, m_targetId).arg(*m_serial);
}

void DeviceTabViewModel::setTransport(const QString& transport) {
    if (transport == m_transport || !m_choosing ||
        (transport != jlinkTransport() && transport != bleTransport() &&
         transport != nfcTransport()) ||
        (transport == bleTransport() && m_context.ble == nullptr) ||
        (transport == nfcTransport() && m_context.nfc == nullptr) ||
        (transport == jlinkTransport() && !jlinkEnabled())) { // plan 0078 (ADR-0507)
        return;
    }
    m_transport = transport;
    m_jlinkKept = false; // plan 0078 (R1, D17): the user chose a view; a kept J-Link view ends
    if (m_context.settings != nullptr && !m_context.settings->readOnly() &&
        m_context.settings->isRegistered(lastTransportKey)) {
        if (const Status stored = m_context.settings->setValue(lastTransportKey, transport);
            !stored) {
            qCWarning(lcGui) << "Could not store" << lastTransportKey;
        }
    }
    transportChanged(); // signal
}

QString DeviceTabViewModel::pageDisabledReason(const QString& pageId) const {
    // Plan 0044: a remote tab's Flash page offers the remote operations (RemoteJoinViewModel).
    if (!isBle() || m_context.pages == nullptr) {
        return {};
    }
    const PageDescriptor* page = m_context.pages->find(pageId);
    if (page == nullptr || !page->needsOperations) {
        return {};
    }
    // ADR-0229.
    return tr("Flashing needs a J-Link. Open a J-Link tab to flash this device.");
}

void DeviceTabViewModel::setCurrentPage(const QString& pageId) {
    if (pageId == m_currentPage) {
        return;
    }
    if (pageId == wizardPageId()) {
        // Plan 0052: the wizard view, while the wizard is open (also while choosing a device).
        if (!m_wizard->isOpen()) {
            return;
        }
        m_pageBeforeWizard = m_currentPage;
    } else if (!m_pageIds.contains(pageId) || !pageAvailable(pageId) ||
               !pageDisabledReason(pageId).isEmpty()) {
        return;
    }
    // Plan 0042: leaving the STICKER Configuration page with form changes asks (Discard / Stay);
    // moving to and from the wizard view never asks (ADR-0456).
    if (m_currentPage == QLatin1String(StickerConfigViewModel::pageId) &&
        pageId != wizardPageId()) {
        auto* config = qobject_cast<StickerConfigViewModel*>(
            pageViewModel(QString::fromLatin1(StickerConfigViewModel::pageId)));
        if (config != nullptr && !config->guardPageLeave(pageId)) {
            return;
        }
    }
    m_currentPage = pageId;
    currentPageChanged(); // signal
}

QString DeviceTabViewModel::unsavedChangesText() const {
    const auto* config = qobject_cast<const StickerConfigViewModel*>(
        pageViewModel(QString::fromLatin1(StickerConfigViewModel::pageId)));
    QString text = config != nullptr ? config->unsavedText() : QString();
    // Plan 0043 step 6: the 1-Wire slots of the Tools page.
    if (const auto* tools = qobject_cast<const StickerToolsViewModel*>(
            pageViewModel(QString::fromLatin1(StickerToolsViewModel::pageId)));
        text.isEmpty() && tools != nullptr) {
        text = tools->unsavedText();
    }
    return text;
}

void DeviceTabViewModel::holdNfcReader(const QObject* owner, const QString& reader) {
    const auto found = std::ranges::find(m_nfcHolds, owner, &NfcHold::owner);
    const QString before = found != m_nfcHolds.end() ? found->reader : QString();
    if (reader == before) {
        return;
    }
    qCInfo(lcGui) << "NFC reader" << (reader.isEmpty() ? before : reader)
                  << (reader.isEmpty() ? "released by a tool" : "held by a tool");
    if (found != m_nfcHolds.end()) {
        m_nfcHolds.erase(found);
    }
    if (!reader.isEmpty()) {
        m_nfcHolds.push_back(NfcHold{.owner = owner, .reader = reader});
    }
    if (m_context.nfcReaderHoldChanged) {
        m_context.nfcReaderHoldChanged(); // every tab's watch
    } else if (m_sticker != nullptr) {
        m_sticker->refreshWatch();
    }
}

bool DeviceTabViewModel::holdsNfcReader(const QString& reader) const {
    return !reader.isEmpty() && std::ranges::any_of(m_nfcHolds, [&reader](const NfcHold& hold) {
        return hold.reader == reader;
    });
}

void DeviceTabViewModel::discardUnsavedChanges() const {
    if (auto* config = qobject_cast<StickerConfigViewModel*>(
            pageViewModel(QString::fromLatin1(StickerConfigViewModel::pageId)))) {
        config->discardChanges();
    }
    if (auto* tools = qobject_cast<StickerToolsViewModel*>(
            pageViewModel(QString::fromLatin1(StickerToolsViewModel::pageId)))) {
        tools->discardChanges(); // plan 0043 step 6
    }
}

void DeviceTabViewModel::onWizardOpenChanged() {
    if (m_wizard->isOpen()) {
        keepWizardSession();            // ADR-0300: a wizard opened on the tab
        setCurrentPage(wizardPageId()); // the wizard view replaces the page area
        return;
    }
    if (m_wizardChainPending || m_shuttingDown) {
        // Plan 0056 (D-8): the next wizard of the chain opens on the next event-loop turn; the
        // page stays on the wizard view (no flicker) and the wizards' session is kept.
        return;
    }
    onWizardClosed();
}

void DeviceTabViewModel::onWizardClosed() {
    // Closed: the page shown before it, unless a hand-off chose another page meanwhile.
    if (m_currentPage == wizardPageId()) {
        QString page = m_pageBeforeWizard;
        if (!m_pageIds.contains(page) || !pageAvailable(page) ||
            !pageDisabledReason(page).isEmpty()) {
            page = firstUsablePage();
        }
        m_currentPage = page;
        currentPageChanged(); // signal
    }
    m_pageBeforeWizard.clear();
    // ADR-0300: the last wizard on the tab closed without a hand-off to another per-tab wizard:
    // the wizards' probe-only session is released when idle (a promoted session is not theirs).
    releaseWizardSessionWhenIdle();
}

void DeviceTabViewModel::setWizardChainPending(bool pending) {
    if (m_wizardChainPending == pending) {
        return;
    }
    m_wizardChainPending = pending;
    if (!pending && !m_shuttingDown && !m_wizard->isOpen()) {
        onWizardClosed(); // the chained open failed
    }
}

QString DeviceTabViewModel::busyPage() const { return m_busy ? m_busy->pageId : QString(); }

QString DeviceTabViewModel::busyText() const { return m_busy ? m_busy->text : QString(); }

QString DeviceTabViewModel::busyConfirmText() const {
    return m_busy ? m_busy->confirmText : QString();
}

QObject* DeviceTabViewModel::pageViewModel(const QString& pageId) const {
    const auto index = m_pageIds.indexOf(pageId);
    return index >= 0 ? m_pageViewModels.at(index) : nullptr;
}

device::DeviceSession* DeviceTabViewModel::session() const { return m_session.get(); }

device::BleSession* DeviceTabViewModel::bleSession() const { return m_bleSession.get(); }

device::ConsoleSession* DeviceTabViewModel::consoleSession() const {
    if (m_session) {
        return m_session.get();
    }
    if (m_remoteSession) {
        return m_remoteSession.get();
    }
    return m_bleSession.get();
}

remote::RemoteConsoleSession* DeviceTabViewModel::remoteSession() const {
    return m_remoteSession.get();
}

const device::DeviceProfile& DeviceTabViewModel::profile() const { return *m_profile; }

QString DeviceTabViewModel::profileId() const {
    return m_profile != nullptr ? toQString(m_profile->id) : QString();
}

QString DeviceTabViewModel::consoleTargetId() const { return m_targetId; }

const std::shared_ptr<device::ConsoleLog>& DeviceTabViewModel::consoleLog() const {
    return m_consoleLog;
}

bool DeviceTabViewModel::configure(const QString& profileId, const QString& requestedTarget,
                                   std::uint32_t serial, const QString& product) {
    const device::DeviceProfile* profile = device::ProfileRegistry::find(toStdString(profileId));
    if (profile == nullptr ||
        device::findTarget(*profile, toStdString(requestedTarget)) == nullptr || serial == 0) {
        qCWarning(lcGui) << "Tab: unknown configuration" << profileId << requestedTarget << serial;
        return false;
    }
    // ADR-0233 (plan 0033): a J-Link tab always uses the profile's console target; a request for
    // another target opens on it. Plan 0039 (ADR-0274): a profile without a console (STM32 chip)
    // keeps the chosen chip.
    const QString targetId = toQString(device::tabTargetId(*profile, toStdString(requestedTarget)));
    if (targetId != requestedTarget) {
        qCInfo(lcGui) << "Tab: target" << requestedTarget << "->" << targetId << "(ADR-0233)";
    }
    if ((m_session && m_serial != serial) || m_bleSession || m_remoteSession) {
        releaseSession();
    }
    if (isNfc()) {
        m_sticker->reset(); // plan 0042
    }
    m_profile = profile;
    m_targetId = targetId;
    m_serial = serial;
    m_product = product;
    m_bleId.clear();
    m_bleName.clear();
    if (m_transport != jlinkTransport()) {
        m_transport = jlinkTransport();
        transportChanged(); // signal
    }
    m_choosing = false;
    ensureAvailablePage();
    m_connection->setProduct(product);
    m_connection->setOpenError(std::nullopt);
    m_connection->loadOptions(m_serial, *device::findTarget(*profile, toStdString(targetId)));
    m_picker->setActive(false);
    m_blePicker->setActive(false);
    titleChanged();         // signal
    configurationChanged(); // signal
    updateState();
    return true;
}

bool DeviceTabViewModel::changeTarget(const QString& targetId) {
    if (m_profile == nullptr || !m_serial || isBle() || device::hasConsole(*m_profile) ||
        device::findTarget(*m_profile, toStdString(targetId)) == nullptr || isBusy()) {
        return false;
    }
    if (targetId == m_targetId) {
        return true;
    }
    const std::uint32_t serial = m_serial.value_or(0); // checked above
    qCInfo(lcGui) << "Tab: chip" << m_targetId << "->" << targetId;
    releaseSession();
    return configure(toQString(m_profile->id), targetId, serial, m_product);
}

bool DeviceTabViewModel::configureBle(const QString& profileId, const QString& deviceId,
                                      const QString& name) {
    const device::DeviceProfile* profile = device::ProfileRegistry::find(toStdString(profileId));
    const QString id = toQString(ble::canonicalDeviceId(toStdString(deviceId)));
    if (profile == nullptr || !profile->ble || id.isEmpty() ||
        device::findTarget(*profile, profile->ble->consoleTargetId) == nullptr) {
        qCWarning(lcGui) << "Tab: unknown Bluetooth configuration" << profileId << deviceId;
        return false;
    }
    if (m_session || m_remoteSession ||
        (m_bleSession && !ble::sameDeviceId(toStdString(m_bleId), toStdString(id)))) {
        releaseSession();
    }
    if (isNfc()) {
        m_sticker->reset(); // plan 0042
    }
    m_profile = profile;
    m_targetId = toQString(profile->ble->consoleTargetId);
    m_serial.reset();
    m_product.clear();
    m_bleId = id;
    m_bleName = name;
    if (m_transport != bleTransport()) {
        m_transport = bleTransport();
        transportChanged(); // signal
    }
    m_choosing = false;
    // Plan 0012: e.g. Flash: the first page this tab can use (Console).
    ensureAvailablePage();
    m_connection->setOpenError(std::nullopt);
    m_connection->loadBleOptions(m_bleId, m_bleName);
    m_picker->setActive(false);
    m_blePicker->setActive(false);
    titleChanged();         // signal
    configurationChanged(); // signal
    updateState();
    return true;
}

bool DeviceTabViewModel::configureRemote(const QString& code, const QUrl& relay) {
    const auto parsed = remote::SessionCode::parse(toStdString(code));
    const auto relayUrl = remote::parseRelayUrl(toStdString(relay.toString()));
    const device::DeviceProfile* profile = device::ProfileRegistry::find("chester");
    if (!parsed || !relayUrl || profile == nullptr) {
        qCWarning(lcGui) << "Tab: invalid remote session" << code << relay;
        return false;
    }
    releaseSession();
    if (isNfc()) {
        m_sticker->reset(); // plan 0042
    }
    m_remoteJoin->setLeft(false); // ADR-0429: another session
    m_profile = profile;
    m_targetId = toQString(device::consoleTargetId(*profile));
    m_serial.reset();
    m_product.clear();
    m_bleId.clear();
    m_bleName.clear();
    m_remoteCode = toQString(parsed->text());
    m_remoteRelay = *relayUrl;
    if (m_transport != remoteTransport()) {
        m_transport = remoteTransport();
        transportChanged(); // signal
    }
    m_choosing = false;
    m_lastIdentity.reset();
    ensureAvailablePage();
    m_connection->setOpenError(std::nullopt);
    m_picker->setActive(false);
    m_blePicker->setActive(false);
    titleChanged();         // signal
    configurationChanged(); // signal
    updateState();
    return true;
}

bool DeviceTabViewModel::sessionFailed() const {
    // Stopped with an error = a fatal error (dead). Stopped without one is a deliberate suspend()
    // and still a working session (review S18).
    const device::ConsoleSession* session = consoleSession();
    return session != nullptr && session->connection().state == device::ConnectionState::Stopped &&
           session->connection().error.has_value();
}

Status DeviceTabViewModel::ensureSession(bool connectTarget) {
    if (isRemote()) {
        return std::unexpected(makeError(ErrorCode::UsageInvalidArgument,
                                         "operations of a remote tab go through the host"));
    }
    if (isBle()) {
        return std::unexpected(
            makeError(ErrorCode::UsageInvalidArgument, "operations need a J-Link (Bluetooth tab)"));
    }
    if (isNfc()) {
        return std::unexpected(
            makeError(ErrorCode::UsageInvalidArgument, "operations need a J-Link (STICKER tab)"));
    }
    if (m_busy) {
        return std::unexpected(makeError(ErrorCode::InternalBusy, "the tab is busy"));
    }
    if (m_session && !sessionFailed()) {
        // M4 (ADR-0069): a probe-only session is promoted when a page needs the target.
        if (connectTarget && m_session->connection().state == device::ConnectionState::ProbeOpen) {
            return promoteSession();
        }
        return {};
    }
    // A stopped session (fatal error) is replaced by a new one (S1).
    releaseSession();
    return openSession(connectTarget);
}

Status DeviceTabViewModel::promoteSession() {
    const device::TargetProfile* target =
        m_profile != nullptr ? device::findTarget(*m_profile, toStdString(m_targetId)) : nullptr;
    const bool attachRtt = target != nullptr && !target->rttTerminal.empty();
    Status promoted = m_session->startConnection(attachRtt);
    if (promoted) {
        // ADR-0300: a promoted session is the tab's connection, no longer the wizards'.
        m_wizardSession = false;
        m_releaseWizardSession = false;
    }
    return promoted;
}

Status DeviceTabViewModel::ensureWizardSession() {
    const device::DeviceSession* before = m_session.get();
    if (Status status = ensureSession(false); !status) {
        return status;
    }
    if (m_session && m_session.get() != before) {
        m_wizardSession = true; // opened probe-only for the wizards (ADR-0300)
    }
    return {};
}

void DeviceTabViewModel::keepWizardSession() {
    m_releaseWizardSession = false;
    disconnect(m_releaseWatch);
}

void DeviceTabViewModel::releaseWizardSessionWhenIdle() {
    if (!m_wizardSession) {
        return;
    }
    m_releaseWizardSession = true;
    disconnect(m_releaseWatch);
    if (m_session) {
        // Queued: the operation has ended (runningOperation() is empty) when it is delivered.
        m_releaseWatch = connect(
            m_session.get(), &device::DeviceSession::operationFinished, this,
            [this] { tryReleaseWizardSession(); }, Qt::QueuedConnection);
    }
    tryReleaseWizardSession();
}

void DeviceTabViewModel::tryReleaseWizardSession() {
    if (!m_releaseWizardSession) {
        return;
    }
    if (!m_wizardSession || !m_session) {
        keepWizardSession(); // nothing (left) to release
        return;
    }
    if (isBusy() || m_session->runningOperation().has_value()) {
        return; // when idle (busyChanged / operationFinished call again)
    }
    keepWizardSession();
    qCInfo(lcGui) << "Releasing the wizards' probe-only session";
    disconnectDevice();
}

void DeviceTabViewModel::openWizard(const QString& wizardId, bool fromRemote) {
    if (m_context.openWizard) {
        m_context.openWizard(wizardId, this, fromRemote);
    }
}

Status DeviceTabViewModel::openSession(bool connectTarget) {
    if (isNfc()) {
        return std::unexpected(
            makeError(ErrorCode::UsageInvalidArgument, "a STICKER tab has no console session"));
    }
    if (isBle()) {
        return openBleSession();
    }
    if (isRemote()) {
        return openRemoteSession();
    }
    if (m_choosing || !m_serial || m_profile == nullptr) {
        return std::unexpected(makeError(ErrorCode::UsageInvalidArgument, "no probe chosen"));
    }
    const std::string targetId = toStdString(m_targetId);
    const device::TargetProfile* target = device::findTarget(*m_profile, targetId);
    if (target == nullptr) {
        return std::unexpected(
            makeError(ErrorCode::UsageInvalidArgument, "unknown target '" + targetId + "'"));
    }
    if (m_context.registry == nullptr) {
        return std::unexpected(makeError(ErrorCode::InternalUnexpected, "no session registry"));
    }
    const jlink::LocatorOptions locatorOptions =
        m_context.locatorOptions ? m_context.locatorOptions() : jlink::LocatorOptions{};
    auto location = jlink::locateLibrary(locatorOptions);
    if (!location) {
        return std::unexpected(std::move(location).error());
    }

    const ConnectionOptions& options = m_connection->options();
    device::SessionOptions sessionOptions;
    sessionOptions.profile = m_profile;
    sessionOptions.targetId = target->id;
    sessionOptions.probeSn = m_serial;
    sessionOptions.speedKhz = options.sessionSpeedKhz(); // nullopt = automatic (ADR-0111)
    sessionOptions.latencyMs = options.latencyMs;
    sessionOptions.autoReconnect = options.autoReconnect;
    sessionOptions.resetOnOpen = options.resetOnOpen;
    // A target without an RTT console (CHESTER lte) connects without RTT.
    sessionOptions.attachRtt = !target->rttTerminal.empty();
    sessionOptions.connectTarget = connectTarget; // false: a wizard's probe-only session
    // nullopt = the default console file; an empty path = none.
    if (!options.logToFile) {
        sessionOptions.consoleFile = std::filesystem::path();
    }
    sessionOptions.consoleLog = m_consoleLog;
    // ADR-0114: nRF Util is located with the settings at the time a modem update is requested, so
    // a path changed in Settings (or by the setup wizard) reaches an open session. Called on this
    // (GUI) thread; the SettingsStore outlives the tabs and their sessions.
    sessionOptions.nrfUtilProvider = [settings = m_context.settings] {
        return nrfutil::defaultLocatorOptions(std::nullopt,
                                              settings != nullptr ? settings->settings() : nullptr);
    };

    auto opened =
        device::DeviceSession::open(*m_context.registry, *location, std::move(sessionOptions));
    if (!opened) {
        return std::unexpected(std::move(opened).error());
    }
    m_session = std::move(*opened);
    m_connection->touchRememberedProbe();
    adoptSession(*m_session);
    return {};
}

Status DeviceTabViewModel::openBleSession() {
    if (m_choosing || m_bleId.isEmpty() || m_profile == nullptr || !m_profile->ble) {
        return std::unexpected(makeError(ErrorCode::UsageInvalidArgument, "no device chosen"));
    }
    if (m_context.registry == nullptr || m_context.ble == nullptr) {
        return std::unexpected(makeError(ErrorCode::InternalUnexpected, "no Bluetooth service"));
    }
    const ConnectionOptions& options = m_connection->options();
    device::BleSessionOptions sessionOptions{.profile = m_profile,
                                             .deviceId = toStdString(m_bleId),
                                             .deviceName = toStdString(m_bleName),
                                             .autoReconnect = options.autoReconnect,
                                             .consoleFile = std::nullopt,
                                             .consoleLog = m_consoleLog};
    if (!options.logToFile) {
        sessionOptions.consoleFile = std::filesystem::path(); // none
    }
    auto opened = device::BleSession::open(*m_context.registry, m_context.ble->host(),
                                           std::move(sessionOptions));
    if (!opened) {
        return std::unexpected(std::move(opened).error());
    }
    m_bleSession = std::move(*opened);
    m_connection->touchRememberedBleDevice();
    connect(m_bleSession.get(), &device::BleSession::pairingPrompt, this,
            [this] { m_connection->setPairingPending(true); });
    connect(m_bleSession.get(), &device::BleSession::pairingFinished, this,
            [this](const Status&) { m_connection->setPairingPending(false); });
    // Plan 0069 F1b (ADR-0471): the app's own passkey dialog.
    connect(m_bleSession.get(), &device::BleSession::passkeyRequested, this,
            [this, session = QPointer<device::BleSession>(m_bleSession.get())](quint64 request) {
                m_connection->setPairingPending(false); // the app asks, not the system
                m_connection->requestPasskey(
                    request, [session, request](std::optional<std::uint32_t> passkey) {
                        if (session.isNull()) {
                            return; // released meanwhile: its link cancels the request
                        }
                        if (const Status answered = session->providePasskey(request, passkey);
                            !answered) {
                            qCWarning(lcGui)
                                << "Passkey not passed on:" << toQString(answered.error().detail);
                        }
                    });
            });
    connect(m_bleSession.get(), &device::BleSession::passkeyCancelled, this,
            [this](quint64 request) { m_connection->closePasskey(request); });
    adoptSession(*m_bleSession);
    return {};
}

Status DeviceTabViewModel::openRemoteSession() {
    if (m_choosing || m_remoteCode.isEmpty()) {
        return std::unexpected(makeError(ErrorCode::UsageInvalidArgument, "no session code"));
    }
    auto code = remote::SessionCode::parse(toStdString(m_remoteCode));
    if (!code) {
        return std::unexpected(std::move(code).error());
    }
    m_remoteSession = std::make_unique<remote::RemoteConsoleSession>(
        remote::JoinOptions{.relay = m_remoteRelay,
                            .code = *code,
                            .appVersion = std::string(buildInfo().version),
                            .relayLimits = {},
                            .transcript = {},
                            .idleNoticeAfter = std::chrono::minutes(30),
                            .consoleLog = m_consoleLog});
    connect(m_remoteSession.get(), &remote::RemoteConsoleSession::transcriptReplaced, this,
            &DeviceTabViewModel::consoleReplaced);
    connect(m_remoteSession.get(), &remote::RemoteConsoleSession::hostHelloReceived, this, [this] {
        // Plan 0059 (ADR-0415): the console rules of the host's profile (CHESTER for an older
        // host; the neutral console profile for one this build does not know).
        if (m_remoteSession && &m_remoteSession->profile() != m_profile) {
            m_profile = &m_remoteSession->profile();
            m_targetId = toQString(device::consoleTargetId(*m_profile));
            configurationChanged(); // signal
        }
        titleChanged(); // signal
    });
    connect(m_remoteSession.get(), &remote::RemoteConsoleSession::joinStateChanged, this,
            &DeviceTabViewModel::titleChanged);
    adoptSession(*m_remoteSession);
    return {};
}

void DeviceTabViewModel::adoptSession(device::ConsoleSession& session) {
    // Plan 0044: never a silent shell query to a remote host's device (no `info show`, so the
    // command tree is never learned either).
    if (!isRemote()) {
        m_queries->setSession(&session);
        // Plan 0028 (D7): `info show` on every Connected (0021 ADR-0166), the console file name.
        m_infoWatcher = std::make_unique<device::DeviceInfoWatcher>(session, *m_queries);
        connect(m_infoWatcher.get(), &device::DeviceInfoWatcher::infoChanged, this,
                &DeviceTabViewModel::deviceInfoChanged);
        connect(m_infoWatcher.get(), &device::DeviceInfoWatcher::answered, this,
                &DeviceTabViewModel::deviceInfoQueried);
    }
    // Review round 1 (R6): the identity the session adopted (`info show` or the boot banner).
    connect(&session, &device::ConsoleSession::firmwareIdentityAdopted, this, [this] {
        if (const device::ConsoleSession* current = consoleSession()) {
            m_lastIdentity = current->adoptedIdentity();
        }
    });
    connect(&session, &device::ConsoleSession::connectionChanged, this,
            &DeviceTabViewModel::onConnectionChanged);
    connect(&session, &device::ConsoleSession::warning, this,
            [this](const Error& warning) { m_connection->setWarning(warning); });
    m_connection->setOpenError(std::nullopt);
    m_connection->setConnection(session.connection());
    sessionChanged(); // signal
    updateState();
}

void DeviceTabViewModel::releaseSession() {
    std::unique_ptr<device::ConsoleSession> session;
    if (m_session) {
        session = std::move(m_session);
    } else if (m_bleSession) {
        session = std::move(m_bleSession);
    } else if (m_remoteSession) {
        session = std::move(m_remoteSession);
    } else {
        return;
    }
    session->disconnect(this);
    m_wizardSession = false; // ADR-0300
    keepWizardSession();
    m_queries->setSession(nullptr);
    resetInfoWatcher();
    m_connection->setPairingPending(false);
    m_connection->closePasskey(std::nullopt); // plan 0069: the session's dialog goes with it
    // J-Link: joins the worker, releases the probe lock and the registry slot. The worker unloads
    // its library copy under the process-wide load lock (ADR-0093): this can wait for a library
    // load of the probe scanner in progress (review S19, see probe_scanner.h). Bluetooth: returns
    // at once, the BLE thread closes the link (BleSession).
    session->close();
    m_retiredSessions.push_back(std::move(session));
    QMetaObject::invokeMethod(this, [this] { m_retiredSessions.clear(); }, Qt::QueuedConnection);
    m_connection->setConnection(std::nullopt);
    sessionChanged(); // signal
    updateState();
}

void DeviceTabViewModel::connectDevice() {
    if (m_choosing || isBusy() || isNfc()) { // plan 0042: the STICKER tab reads on its own
        return;
    }
    if (device::ConsoleSession* session = consoleSession()) {
        const device::ConnectionState current = session->connection().state;
        if (current == device::ConnectionState::Connected ||
            current == device::ConnectionState::Connecting) {
            return;
        }
        if (current == device::ConnectionState::ProbeOpen && m_session) {
            // M4 (ADR-0069): promote the probe-only session; the probe lock stays held.
            Status promoted = promoteSession();
            if (promoted) {
                return;
            }
            if (promoted.error().code == ErrorCode::InternalBusy) {
                // An operation (a wizard's Diagnose) runs on the session (review V4): keep it and
                // show why; Connect works again when the operation has finished.
                qCInfo(lcGui) << "Connect refused:" << toQString(promoted.error().detail);
                m_connection->setOpenError(std::move(promoted).error());
                updateState();
                return;
            }
        }
        // A stopped or failed session is replaced by a fresh one (new options apply).
        releaseSession();
    }
    if (Status status = openSession(); !status) {
        qCInfo(lcGui) << "Connect failed:" << toQString(idOf(status.error().code))
                      << toQString(status.error().detail);
        addMarker(
            markerText(QT_TRANSLATE_NOOP("hwio::gui::DeviceTabViewModel", "— disconnected: %1 —"),
                       {ConnectionViewModel::shortCauseText(status.error())}));
        m_connection->setOpenError(std::move(status).error());
        updateState();
    }
}

void DeviceTabViewModel::disconnectDevice() {
    if (isBusy() || isNfc()) {
        return;
    }
    const bool hadSession = consoleSession() != nullptr;
    const bool leaving = hadSession && isRemote();
    if (leaving) {
        m_remoteJoin->setLeft(true); // ADR-0429: before releaseSession() re-attaches the view model
    }
    releaseSession();
    m_connection->setOpenError(std::nullopt);
    if (leaving) {
        addMarker(markerText(
            QT_TRANSLATE_NOOP("hwio::gui::DeviceTabViewModel", "— you left the session —")));
    } else if (hadSession) {
        addMarker(
            markerText(QT_TRANSLATE_NOOP("hwio::gui::DeviceTabViewModel", "— disconnected —")));
    }
    updateState();
}

void DeviceTabViewModel::reconnect() {
    if (isBusy() || m_choosing || isNfc()) {
        return;
    }
    device::ConsoleSession* session = consoleSession();
    if (session != nullptr &&
        (session->connection().state == device::ConnectionState::Disconnected ||
         session->connection().state == device::ConnectionState::Connected)) {
        if (const Status status = session->reconnect(); status) {
            return;
        }
    }
    connectDevice();
}

void DeviceTabViewModel::chooseAnotherDevice() {
    // ADR-0459: the NFC STICKER tab's [Choose another device] goes through the unsaved-changes
    // guard (plan 0042, ADR-0456): form changes or an open alarm wizard ask first.
    if (isBusy()) {
        return;
    }
    if (const QString unsaved = unsavedChangesText(); !unsaved.isEmpty()) {
        chooseAnotherConfirmationNeeded(unsaved); // signal
        return;
    }
    chooseAnotherProbe();
}

void DeviceTabViewModel::discardAndChooseAnotherDevice() {
    if (isBusy()) {
        return;
    }
    discardUnsavedChanges(); // cancels the alarm wizard, reverts the form
    chooseAnotherProbe();
}

QString DeviceTabViewModel::wizardOwnsDeviceText() {
    return tr("Close the wizard first: it works on this tab's device.");
}

void DeviceTabViewModel::chooseAnotherProbe() {
    if (m_wizard->isOpen() && m_context.wizards != nullptr) {
        const WizardDescriptor* open = m_context.wizards->find(m_wizard->wizardId());
        if (open != nullptr && open->localDeviceOnly) {
            // Plan 0056 (D-11): the wizard owns the tab's device choice.
            if (m_context.showToast) {
                m_context.showToast(wizardOwnsDeviceText());
            }
            return;
        }
    }
    // Plan 0078 (D17): a J-Link tab keeps J-Link only until it chooses another device; a
    // Bluetooth or NFC tab stays on its transport (a remote tab is moved by
    // chooseAnotherProbeForWizard()).
    const bool wasJLink = m_transport == jlinkTransport();
    chooseAnotherProbeForWizard();
    if (wasJLink && m_choosing && !jlinkEnabled()) {
        showDefaultLocalTransport();
    }
}

void DeviceTabViewModel::chooseAnotherProbeForWizard() {
    if (isBusy()) {
        return;
    }
    handOverToUser(); // ADR-0260: the user changes the device of an AI tab
    releaseSession();
    m_sticker->reset();     // plan 0042
    m_lastIdentity.reset(); // plan 0028 (D14): another device
    m_connection->setOpenError(std::nullopt);
    m_pairing = false;
    m_choosing = true;
    if (m_transport == jlinkTransport() && !jlinkEnabled()) {
        // Plan 0078 (D13, D17): a J-Link wizard (connect, flash) chooses another probe on this
        // tab: the J-Link view is kept while J-Link use is off (chooseAnotherProbe() then moves
        // a tab the user leaves to defaultLocalTransport()).
        m_jlinkKept = true;
    }
    if (isRemote()) {                          // plan 0044: back to the picker of a local device
        m_transport = defaultLocalTransport(); // plan 0078
        m_remoteCode.clear();
        transportChanged(); // signal
    }
    titleChanged();         // signal
    configurationChanged(); // signal
    updateState();
    m_picker->updateFromScanner();
    m_nfcPicker->update();
}

void DeviceTabViewModel::onConnectionChanged(const device::ConnectionEvent& event) {
    m_connection->setConnection(event);
    switch (event.state) {
    case device::ConnectionState::Connected:
        m_connection->setPairingPending(false);
        if (isBle()) {
            addMarker(markerText(
                QT_TRANSLATE_NOOP("hwio::gui::DeviceTabViewModel", "— connected (Bluetooth) —")));
        } else if (isRemote()) {
            addMarker(markerText(
                QT_TRANSLATE_NOOP("hwio::gui::DeviceTabViewModel", "— connected (remote) —")));
        } else {
            addMarker(
                markerText(QT_TRANSLATE_NOOP("hwio::gui::DeviceTabViewModel", "— connected —")));
        }
        consoleAttached(); // signal (`info show`: m_infoWatcher, plan 0028)
        break;
    case device::ConnectionState::Disconnected:
    case device::ConnectionState::Stopped:
        addMarker(event.error ? markerText(QT_TRANSLATE_NOOP("hwio::gui::DeviceTabViewModel",
                                                             "— disconnected: %1 —"),
                                           {ConnectionViewModel::shortCauseText(*event.error)})
                              : markerText(QT_TRANSLATE_NOOP("hwio::gui::DeviceTabViewModel",
                                                             "— disconnected —")));
        break;
    case device::ConnectionState::Connecting:
    case device::ConnectionState::ProbeOpen: // a wizard's probe-only session (ADR-0069)
        break;
    }
    updateState();
    // Plan 0044: an ended remote session stays (read-only: its log can still be saved).
    if (event.state == device::ConnectionState::Stopped && event.error && !isRemote()) {
        // A fatally stopped session is released on the next event-loop turn (never inside its own
        // signal): the probe lock, the library copy and the registry slot are freed, so another
        // program (hwio) can use the probe. Its error stays in the ConnectionViewModel (S18).
        const QPointer<device::ConsoleSession> failed(consoleSession());
        QMetaObject::invokeMethod(
            this,
            [this, failed] {
                if (failed && consoleSession() == failed.data() && sessionFailed()) {
                    releaseSession();
                }
            },
            Qt::QueuedConnection);
    }
}

// ---- plan 0012: pairing (ADR-0227) -----------------------------------------------------------

void DeviceTabViewModel::pairDevice() {
    if (!isBle() || m_choosing || m_pairing || isBusy() || m_context.ble == nullptr) {
        return;
    }
    // A session would keep connecting (and fail unpaired) while the system pairs: none meanwhile.
    releaseSession();
    m_connection->setOpenError(std::nullopt);
    const QPointer<DeviceTabViewModel> self(this);
    const Status started = m_context.ble->pair(
        toStdString(m_bleId), this,
        [this, self](const Status& status, bool alreadyPaired) {
            if (!self) {
                return;
            }
            m_pairing = false;
            m_connection->setPairing(false);
            m_connection->closePasskey(std::nullopt); // the pairing ended (plan 0069)
            if (!status) {
                qCInfo(lcGui) << "Pairing failed:" << toQString(idOf(status.error().code));
                m_connection->setOpenError(status.error());
                updateState();
                return;
            }
            qCInfo(lcGui) << (alreadyPaired ? "Already paired" : "Paired");
            connectDevice();
        },
        // Plan 0069 F1b (ADR-0471): the app's own passkey dialog for the Pair button.
        [this, self, device = toStdString(m_bleId)](std::uint64_t request, bool requested) {
            if (!self) {
                return;
            }
            if (!requested) {
                m_connection->closePasskey(request);
                return;
            }
            m_connection->requestPasskey(request, [this, self, device,
                                                   request](std::optional<std::uint32_t> passkey) {
                if (!self || m_context.ble == nullptr) {
                    return;
                }
                if (const Status answered = m_context.ble->providePasskey(device, request, passkey);
                    !answered) {
                    qCWarning(lcGui)
                        << "Passkey not passed on:" << toQString(answered.error().detail);
                }
            });
        });
    if (!started) {
        m_connection->setOpenError(started.error());
        updateState();
        return;
    }
    m_pairing = true;
    m_connection->setPairing(true);
    updateState();
}

// ---- 0021: the firmware in the device (ADR-0166)
// --------------------------------------------------

const device::DeviceInfo& DeviceTabViewModel::deviceInfoFields() const noexcept {
    static const device::DeviceInfo none;
    return m_infoWatcher ? m_infoWatcher->info() : none;
}

QVariantMap DeviceTabViewModel::deviceInfo() const {
    const device::DeviceInfo& info = deviceInfoFields();
    const bool valid = info.hasFirmware();
    return {
        {QStringLiteral("valid"), valid},
        {QStringLiteral("fwName"), toQString(info.fwName())},
        {QStringLiteral("fwVersion"), toQString(info.fwVersion())},
        {QStringLiteral("text"),
         valid ? QStringLiteral("%1 %2").arg(toQString(info.fwName()), toQString(info.fwVersion()))
               : QString()}};
}

void DeviceTabViewModel::refreshDeviceInfo() {
    if (m_infoWatcher) {
        m_infoWatcher->refresh();
    }
}

// The session goes away: its watcher too (the device info of the tab is cleared).
void DeviceTabViewModel::resetInfoWatcher() {
    if (!m_infoWatcher) {
        return;
    }
    const bool hadInfo = !m_infoWatcher->info().fields.empty();
    m_infoWatcher.reset();
    if (hadInfo) {
        deviceInfoChanged(); // signal
    }
}

void DeviceTabViewModel::addMarker(const LocalizedText& text) {
    m_consoleLog->appendMarker(device::Channel::Shell, toStdString(text.translated),
                               toStdString(text.english));
    // Plan 0012 (ADR-0082): a Bluetooth console has no log channel; its pane stays hidden while
    // the channel is empty, so the markers go to the shell only.
    if (!isBle() && !isRemote()) {
        m_consoleLog->appendMarker(device::Channel::Log, toStdString(text.translated),
                                   toStdString(text.english));
    }
}

LocalizedText DeviceTabViewModel::markerText(const char* source,
                                             std::initializer_list<TextArg> args) {
    return localizedText("hwio::gui::DeviceTabViewModel", source, args);
}

void DeviceTabViewModel::setBusy(const QString& pageId, QString busyText, QString confirmText,
                                 std::function<void()> cancel) {
    if (m_busy && m_busy->pageId != pageId) {
        qCWarning(lcGui) << "Tab: page" << pageId << "cannot be busy while" << m_busy->pageId
                         << "is busy; ignored";
        return;
    }
    const bool wasBusy = m_busy.has_value();
    m_busy = BusyState{.pageId = pageId,
                       .text = std::move(busyText),
                       .confirmText = std::move(confirmText),
                       .cancel = std::move(cancel),
                       .cancelled = false};
    if (!wasBusy) {
        addMarker(markerText(QT_TRANSLATE_NOOP("hwio::gui::DeviceTabViewModel", "— paused: %1 —"),
                             {m_busy->text}));
    }
    busyChanged(); // signal
    m_connection->refresh();
    updateState();
}

void DeviceTabViewModel::clearBusy(const QString& pageId) {
    if (!m_busy || m_busy->pageId != pageId) {
        return;
    }
    m_busy.reset();
    if (!m_closePending) {
        addMarker(markerText(QT_TRANSLATE_NOOP("hwio::gui::DeviceTabViewModel", "— resumed —")));
    }
    busyChanged(); // signal
    m_connection->refresh();
    updateState();
    tryReleaseWizardSession(); // ADR-0300: the wizards' session may be released now
    if (m_closePending) {
        // Queued: the page may call clearBusy() inside one of the session's signals.
        QMetaObject::invokeMethod(this, [this] { closeReady(); }, Qt::QueuedConnection);
    }
}

void DeviceTabViewModel::cancelBusy(bool close) {
    if (!m_busy) {
        return;
    }
    if (close) {
        m_closePending = true;
    }
    if (!m_busy->cancelled) {
        m_busy->cancelled = true;
        if (m_busy->cancel) {
            // A copy: the callback may call clearBusy(), which resets m_busy.
            const std::function<void()> cancel = m_busy->cancel;
            cancel();
        }
    }
}

void DeviceTabViewModel::setOpenedBy(const QString& client, std::string clientKey) {
    m_openedByKey = std::move(clientKey);
    if (client != m_openedBy) {
        m_openedBy = client;
        aiStateChanged(); // signal
    }
}

void DeviceTabViewModel::handOverToUser() {
    if (m_openedBy.isEmpty()) {
        return;
    }
    qCInfo(lcGui) << "Tab: the user took over the tab opened by" << m_openedBy;
    m_openedBy.clear();
    m_openedByKey.clear();
    aiStateChanged();       // signal
    configurationChanged(); // signal
}

void DeviceTabViewModel::setAiCommandActive(bool active) {
    if (active != m_aiCommandActive) {
        m_aiCommandActive = active;
        aiStateChanged(); // signal
    }
}

// NOLINTNEXTLINE(readability-make-member-function-const): page contract (plan 0004)
void DeviceTabViewModel::showToast(QString text) {
    if (m_context.showToast) {
        m_context.showToast(std::move(text));
    }
}

// NOLINTNEXTLINE(readability-make-member-function-const): page contract (plan 0004)
void DeviceTabViewModel::openExternalUrl(const QUrl& url) {
    if (m_context.openUrl) {
        m_context.openUrl(url);
    } else {
        QDesktopServices::openUrl(url);
    }
}

// NOLINTNEXTLINE(readability-make-member-function-const): page contract (plan 0004)
void DeviceTabViewModel::copyToClipboard(const QString& text, const QString& toast) {
    if (m_context.copyToClipboard) {
        m_context.copyToClipboard(text, toast);
    }
}

void DeviceTabViewModel::shutdown() {
    // Plan 0052 (review V2): the tab's wizard closes first (its operation is cancelled) while the
    // session still exists.
    m_shuttingDown = true;
    m_wizardChainPending = false;
    if (m_wizard != nullptr) {
        m_wizard->tabClosing(this);
    }
    if (m_picker != nullptr) {
        m_picker->setActive(false);
    }
    if (m_blePicker != nullptr) {
        m_blePicker->setActive(false);
    }
    if (m_nfcPicker != nullptr) {
        m_nfcPicker->setActive(false);
    }
    if (m_sticker != nullptr) {
        m_sticker->shutdown(); // plan 0042: the STICKER session (worker joined)
    }
    if (m_session || m_bleSession || m_remoteSession) {
        // Pages drop their pointers on sessionChanged (contract), before the session is deleted.
        std::unique_ptr<device::ConsoleSession> session;
        if (m_session) {
            session = std::move(m_session);
        } else if (m_bleSession) {
            session = std::move(m_bleSession);
        } else {
            session = std::move(m_remoteSession);
        }
        session->disconnect(this);
        m_queries->setSession(nullptr);
        resetInfoWatcher();
        session->close();
        sessionChanged(); // signal
    }
    m_retiredSessions.clear();
}

void DeviceTabViewModel::retranslate() {
    titleChanged(); // signal
    m_connection->refresh();
    m_picker->retranslate();
    m_blePicker->retranslate();
    m_nfcPicker->retranslate();
    m_sticker->retranslate();
}

void DeviceTabViewModel::updateState() {
    State state = Disconnected;
    bool error = false;
    if (m_choosing) {
        state = ChoosingDevice;
    } else if (m_busy) {
        state = Busy;
    } else if (isNfc()) {
        // Plan 0042: the STICKER session.
        switch (m_sticker->state()) {
        case StickerTabViewModel::Reading:
            state = Connecting;
            break;
        case StickerTabViewModel::Ready:
            state = Connected;
            break;
        case StickerTabViewModel::Idle:
        case StickerTabViewModel::Absent:
        case StickerTabViewModel::Stopped:
            state = Disconnected;
            break;
        }
    } else if (const device::ConsoleSession* session = consoleSession()) {
        switch (session->connection().state) {
        case device::ConnectionState::Connecting:
        case device::ConnectionState::Disconnected: // auto-reconnecting
            state = Connecting;
            break;
        case device::ConnectionState::Connected:
            state = Connected;
            break;
        case device::ConnectionState::ProbeOpen: // the target is not connected (ADR-0069)
        case device::ConnectionState::Stopped:
            state = Disconnected;
            break;
        }
    }
    if (!m_choosing) {
        error = isNfc() ? m_sticker->error().valid() : m_connection->error().valid();
    }
    if (state != m_state || error != m_hasError) {
        m_state = state;
        m_hasError = error;
        stateChanged(); // signal
    }
}

} // namespace hwio::gui
