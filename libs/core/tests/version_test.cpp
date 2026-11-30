#include "hwio/core/app_identity.h"
#include "hwio/core/json.h"
#include "hwio/core/package_kind.h"
#include "hwio/core/version.h"
#include "hwio/core/version_generated.h"

#include <QCoreApplication>
#include <QString>
#include <QStringLiteral>

#include <gtest/gtest.h>

#include <array>
#include <regex>
#include <string>
#include <string_view>

namespace {

TEST(BuildInfo, VersionIsSemver) {
    const hwio::BuildInfo info = hwio::buildInfo();
    // X.Y.Z[-prerelease][+build]
    const std::regex semver(R"(^\d+\.\d+\.\d+(-[0-9A-Za-z.]+)?(\+[0-9A-Za-z.]+)?$)");
    EXPECT_TRUE(std::regex_match(std::string(info.version), semver)) << info.version;
    EXPECT_EQ(info.version, hwio::generated::version);
    EXPECT_TRUE(info.version.starts_with(hwio::generated::versionNumeric) ||
                info.version.find('-') != std::string_view::npos);
}

TEST(BuildInfo, FieldsAreFilled) {
    const hwio::BuildInfo info = hwio::buildInfo();
    EXPECT_FALSE(info.gitHash.empty());
    EXPECT_FALSE(info.compiler.empty());
    EXPECT_TRUE(info.compiler.find("Clang") != std::string_view::npos) << info.compiler;
    EXPECT_TRUE(info.qtRuntime.starts_with("6.")) << info.qtRuntime;
    EXPECT_TRUE(info.qtCompiled.starts_with("6.")) << info.qtCompiled;
}

// Plan 0065 (ADR-0446): the marker switches the kind to "zip" on Windows only, for every compiled
// kind; without it (and on every other OS) the compiled kind is reported.
TEST(PackageKind, ResolveAllCombinations) {
    using hwio::detail::resolvePackageKind;
    const std::array<std::string_view, 5> kinds{"dev", "appimage", "deb", "macos-bundle", "msi"};
    for (const std::string_view kind : kinds) {
        EXPECT_EQ(resolvePackageKind(kind, false, false), kind) << kind;
        EXPECT_EQ(resolvePackageKind(kind, false, true), kind) << kind;
        EXPECT_EQ(resolvePackageKind(kind, true, false), kind) << kind;
        EXPECT_EQ(resolvePackageKind(kind, true, true), "zip") << kind;
    }
}

// The build tree has no marker next to the test executable: the compiled kind.
TEST(PackageKind, BuildTreeReportsTheCompiledKind) {
    EXPECT_EQ(hwio::packageKind(), hwio::generated::packageKind);
    EXPECT_EQ(hwio::packageKind(), hwio::buildInfo().packageKind);
    // Resolved once: the same view on every call.
    EXPECT_EQ(hwio::packageKind().data(), hwio::packageKind().data());
}

TEST(AppIdentity, SetsQtNames) {
    hwio::initApplicationIdentity();
    EXPECT_EQ(QCoreApplication::organizationName(), QStringLiteral("HARDWARIO"));
    EXPECT_EQ(QCoreApplication::organizationDomain(), QStringLiteral("hardwario.com"));
    EXPECT_EQ(QCoreApplication::applicationName(), QStringLiteral("Monitor"));
    EXPECT_EQ(QCoreApplication::applicationVersion(), hwio::toQString(hwio::buildInfo().version));
}

} // namespace
