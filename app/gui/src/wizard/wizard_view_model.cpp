#include "wizard/wizard_view_model.h"

#include "check_list_model.h"
#include "error_info.h"
#include "gui_log.h"
#include "model3d/view_spec.h"
#include "viewmodels/device_tab_view_model.h"
#include "wizard.h"
#include "wizard/wizard_registry.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QHash>
#include <QIODevice>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QLatin1Char>
#include <QLatin1StringView>
#include <QLoggingCategory>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QStringLiteral>
#include <QUrl>
#include <QVariant>
#include <QVariantList>
#include <QVariantMap>
#include <QtContainerFwd>
#include <QtCore/qtmetamacros.h>
#include <QtTranslation>
#include <QtTypes>

#include <array>
#include <cstddef>
#include <expected>
#include <functional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace hwio::gui {

WizardViewModel::WizardViewModel(const WizardRegistry& registry, QObject* parent,
                                 std::function<void(const QString&)> copy)
    : QObject(parent), m_registry(registry), m_copy(std::move(copy)) {}

WizardViewModel::~WizardViewModel() {
    if (!m_wizard.isNull()) {
        m_wizard->disconnect(this);
        m_wizard->cancelOperation();
    }
}

bool WizardViewModel::start(Wizard* wizard, const ErrorInfo& context, DeviceTabViewModel* tab) {
    if (wizard == nullptr) {
        return false;
    }
    if (!m_wizard.isNull()) {
        qCInfo(lcGui).noquote() << "Wizard" << wizard->id() << "refused:" << m_wizard->id()
                                << "is open";
        wizard->deleteLater();
        emit raiseRequested();
        return false;
    }
    wizard->setParent(this); // Qt parent ownership until close()
    m_wizard = wizard;
    m_tab = tab;
    m_tabBound = tab != nullptr;
    m_closing = false;
    connect(wizard, &Wizard::changed, this, &WizardViewModel::onWizardChanged);
    connect(wizard, &Wizard::finished, this, [this](bool completed) { close(completed); });
    connect(wizard, &Wizard::handOff, this,
            [this](const QString& action) { emit handOff(action, m_tab.data()); });
    connect(wizard, &Wizard::handOffError, this,
            [this](const ErrorInfo& error) { emit handOffError(error, m_tab.data()); });
    if (tab != nullptr) {
        // Fallback only: AppViewModel calls tabClosing() before the tab shuts down (review V2).
        // Here the tab is being destroyed already; the wizard's QPointer to it is null.
        connect(tab, &QObject::destroyed, this, [this] {
            if (m_wizard) {
                m_wizard->cancelOperation();
            }
            close(false);
        });
    }
    qCInfo(lcGui).noquote() << "Wizard" << wizard->id() << "opened";
    wizard->start(context, tab);
    emit openChanged();
    emit changed();
    return true;
}

DeviceTabViewModel* WizardViewModel::tab() const { return m_tab.data(); }

void WizardViewModel::tabClosing(const DeviceTabViewModel* tab) {
    if (m_wizard.isNull() || tab == nullptr || m_tab.data() != tab) {
        return;
    }
    qCInfo(lcGui).noquote() << "Wizard" << m_wizard->id() << "closed with its tab";
    m_wizard->cancelOperation();
    m_tabClosing = true;
    close(false); // also when the cancelled operation has not ended yet: the tab goes away
    m_tabClosing = false;
}

QString WizardViewModel::wizardId() const {
    return !m_wizard.isNull() ? m_wizard->id() : QString();
}

QString WizardViewModel::title() const {
    return !m_wizard.isNull() ? m_wizard->title() : QString();
}

QVariantList WizardViewModel::steps() const {
    QVariantList list;
    if (m_wizard.isNull()) {
        return list;
    }
    const WizardStep current = m_wizard->current();
    const std::vector<WizardStep> planned = m_wizard->plannedSteps();
    bool afterCurrent = false;
    bool currentFound = false;
    for (const WizardStep& step : planned) {
        if (!step.showInStepList) {
            continue;
        }
        QString state = QStringLiteral("pending");
        if (step.id == current.id) {
            state = QStringLiteral("current");
            currentFound = true;
            afterCurrent = true;
        } else if (!afterCurrent) {
            state = QStringLiteral("done");
        }
        list.push_back(QVariantMap{{QStringLiteral("id"), step.id},
                                   {QStringLiteral("title"), step.title},
                                   {QStringLiteral("state"), state}});
    }
    if (!currentFound) {
        // The current step is not in the list (e.g. a hidden sub-step): nothing is "done" for sure.
        for (QVariant& item : list) {
            QVariantMap map = item.toMap();
            map[QStringLiteral("state")] = QStringLiteral("pending");
            item = map;
        }
    }
    return list;
}

int WizardViewModel::currentIndex() const {
    if (m_wizard.isNull()) {
        return -1;
    }
    const QString current = m_wizard->current().id;
    int index = 0;
    for (const WizardStep& step : m_wizard->plannedSteps()) {
        if (!step.showInStepList) {
            continue;
        }
        if (step.id == current) {
            return index;
        }
        ++index;
    }
    return -1;
}

QVariantMap WizardViewModel::step() const {
    return !m_wizard.isNull() ? m_wizard->current().toMap() : QVariantMap();
}

QString WizardViewModel::stepLabel() const {
    const int index = currentIndex();
    if (m_wizard.isNull() || index < 0) {
        return {};
    }
    return tr("Step %1 of %2 · %3")
        .arg(index + 1)
        .arg(steps().size())
        .arg(m_wizard->current().title);
}

QString WizardViewModel::stepAnnouncement() const {
    const int index = currentIndex();
    if (m_wizard.isNull()) {
        return {};
    }
    if (index < 0) {
        return m_wizard->current().heading;
    }
    return tr("Step %1 of %2, %3")
        .arg(index + 1)
        .arg(steps().size())
        .arg(m_wizard->current().title);
}

bool WizardViewModel::canBack() const {
    return !m_wizard.isNull() && busyCancelText().isEmpty() && m_wizard->canBack();
}

bool WizardViewModel::canPrimary() const {
    return !m_wizard.isNull() && !m_closing && m_wizard->canPrimary();
}

QString WizardViewModel::busyCancelText() const {
    return !m_wizard.isNull() ? m_wizard->busyCancelText() : QString();
}

bool WizardViewModel::canCancel() const { return m_wizard.isNull() || m_wizard->canCancel(); }

QString WizardViewModel::cancelAcceptText() const {
    return !m_wizard.isNull() ? m_wizard->cancelAcceptText() : QString();
}

QString WizardViewModel::cancelAlternativeText() const {
    return !m_wizard.isNull() ? m_wizard->cancelAlternativeText() : QString();
}

void WizardViewModel::cancelAlternative() {
    if (!m_wizard.isNull() && m_wizard->canCancel() && !cancelAlternativeText().isEmpty()) {
        m_wizard->cancelAlternative();
    }
}

QString WizardViewModel::cancelRejectText() const {
    return !m_wizard.isNull() ? m_wizard->cancelRejectText() : QString();
}

CheckListModel* WizardViewModel::checks() const {
    return !m_wizard.isNull() ? m_wizard->checks() : nullptr;
}

QObject* WizardViewModel::embedded() const {
    return !m_wizard.isNull() ? m_wizard->embeddedViewModel() : nullptr;
}

QUrl WizardViewModel::embeddedSource() const {
    if (m_wizard.isNull()) {
        return {};
    }
    const WizardStep current = m_wizard->current();
    if (current.embedded.isEmpty()) {
        return {};
    }
    // Plan 0008: also for steps of other kinds that name a control (shown below their content).
    return m_registry.embedded(current.embedded);
}

void WizardViewModel::primary() {
    if (canPrimary()) {
        m_wizard->primary();
    }
}

void WizardViewModel::back() {
    if (canBack()) {
        m_wizard->back();
    }
}

void WizardViewModel::choose(const QString& choiceId) {
    if (!m_wizard.isNull()) {
        m_wizard->choose(choiceId);
    }
}

void WizardViewModel::action(const QString& actionId) {
    if (!m_wizard.isNull()) {
        m_wizard->action(actionId);
    }
}

void WizardViewModel::cancel(bool force) {
    if (m_wizard.isNull() || !m_wizard->canCancel()) {
        return;
    }
    if (busyCancelText().isEmpty()) {
        close(false);
        return;
    }
    if (!force) {
        emit cancelConfirmationNeeded(busyCancelText());
        return;
    }
    // [Cancel and close]: the dialog closes when the operation has ended (onWizardChanged).
    m_closing = true;
    m_wizard->cancelOperation();
    if (!m_wizard.isNull() && busyCancelText().isEmpty()) {
        close(false);
        return;
    }
    emit changed();
}

void WizardViewModel::applyEmbeddedOptions(QObject* item) {
    if (item == nullptr || m_wizard.isNull()) {
        return;
    }
    if (m_optionsItem.data() != item) {
        m_optionsItem = item; // a new control: its own values are remembered from now on
        m_optionsDefaults.clear();
    }
    const QVariantMap options = m_wizard->current().embeddedOptions;
    // Keys of an earlier step that this step leaves out: back to the control's own value.
    for (auto it = m_optionsDefaults.begin(); it != m_optionsDefaults.end();) {
        if (!options.contains(it.key())) {
            item->setProperty(it.key().toUtf8().constData(), it.value());
            it = m_optionsDefaults.erase(it);
        } else {
            ++it;
        }
    }
    for (auto it = options.cbegin(); it != options.cend(); ++it) {
        const QByteArray name = it.key().toUtf8();
        if (it.key() == QStringLiteral("vm") ||
            item->metaObject()->indexOfProperty(name.constData()) < 0) {
            qCWarning(lcGui).noquote()
                << "Wizard" << m_wizard->id() << "step" << m_wizard->current().id
                << ": embedded option" << it.key() << "ignored (no such property)";
            continue;
        }
        if (!m_optionsDefaults.contains(it.key())) {
            m_optionsDefaults.insert(it.key(), item->property(name.constData()));
        }
        if (item->property(name.constData()) != it.value() &&
            !item->setProperty(name.constData(), it.value())) {
            qCWarning(lcGui).noquote() << "Wizard" << m_wizard->id() << ": embedded option"
                                       << it.key() << "could not be set";
        }
    }
}

void WizardViewModel::copyText(const QString& text) {
    if (m_copy) {
        m_copy(text); // clipboard + "Copied to clipboard." (ADR-0202)
    }
}

namespace {

// Plan 0074 P2 (ADR-0498): the image file of `name` (a slot id, or a slot id with "-dark"):
// <name>.png (rendered from the CAD model) when it exists, else <name>.svg (the drawing); empty
// when neither exists.
QString illustrationPath(const QString& name) {
    for (const QString& suffix : {QStringLiteral(".png"), QStringLiteral(".svg")}) {
        QString path =
            QStringLiteral(":/qt/qml/HardwarioMonitor/assets/wizard/%1%2").arg(name, suffix);
        if (QFile::exists(path)) {
            return path;
        }
    }
    return {};
}

QUrl qrcUrl(const QString& path) { return {QStringLiteral("qrc") + path}; }

// ADR-0489: the label ids of a labels file and their texts (context hwio::gui::Wizard).
struct LabelText {
    std::string_view id;
    const char* sourceText; // non-owning, a string literal
};

constexpr std::array labelTexts{
    //: Board name on the J-Link wizard drawing (a product name; usually kept as is).
    LabelText{.id = "board", .sourceText = QT_TRANSLATE_NOOP("hwio::gui::Wizard", "CHESTER")},
    //: Name of the application MCU's programming connector on the drawing (as printed on the
    //: board).
    LabelText{.id = "app", .sourceText = QT_TRANSLATE_NOOP("hwio::gui::Wizard", "APP")},
    //: Name of the LTE modem's programming connector on the drawing (as printed on the board).
    LabelText{.id = "lte", .sourceText = QT_TRANSLATE_NOOP("hwio::gui::Wizard", "LTE")},
    //: Name of the LoRaWAN module's programming connector on the drawing (as printed on the board).
    LabelText{.id = "lrw", .sourceText = QT_TRANSLATE_NOOP("hwio::gui::Wizard", "LRW")},
    //: Marker of pin 1 of the connector (the red wire of the flat cable goes there).
    LabelText{.id = "pin-1", .sourceText = QT_TRANSLATE_NOOP("hwio::gui::Wizard", "pin 1")},
    //: The red wire of the J-Link flat cable on the drawing; it marks pin 1 (ADR-0501).
    LabelText{.id = "red-wire", .sourceText = QT_TRANSLATE_NOOP("hwio::gui::Wizard", "Red wire")},
    //: Next to the connector the J-Link cable goes to in this step.
    LabelText{.id = "connect-here",
              .sourceText = QT_TRANSLATE_NOOP("hwio::gui::Wizard", "Connect here")},
};

QString labelsPath(const QString& slot) {
    return QStringLiteral(":/qt/qml/HardwarioMonitor/assets/wizard/%1.labels.json").arg(slot);
}

QHash<QString, std::vector<WizardViewModel::IllustrationLabel>> loadLabelSets() {
    QHash<QString, std::vector<WizardViewModel::IllustrationLabel>> sets;
    for (const QString& slot : WizardViewModel::illustrationSlots()) {
        QFile file(labelsPath(slot));
        if (!file.exists()) {
            continue;
        }
        if (!file.open(QIODevice::ReadOnly)) {
            qCWarning(lcGui).noquote() << "Illustration labels" << file.fileName()
                                       << "could not be read:" << file.errorString();
            continue;
        }
        // One byte more than the bound, so that an over-long file is rejected by the parser.
        auto parsed = WizardViewModel::parseIllustrationLabels(
            file.read(WizardViewModel::maxIllustrationLabelsFileSize + 1));
        if (!parsed) {
            qCWarning(lcGui).noquote()
                << "Illustration labels" << file.fileName() << "ignored:" << parsed.error();
            continue;
        }
        sets.emplace(slot, std::move(*parsed));
    }
    return sets;
}

// Plan 0074 S4: the labels of a slot's 3D model, in the order of its view file.
struct ModelLabel {
    QString id;
    bool highlight = false;
};

// Every <slot>.view.json of the wizard assets that parses and whose label ids all have a text
// (a broken file is logged; its slot shows the picture). The model file itself is loaded by
// ModelView, which falls back to the picture when it cannot be loaded or drawn.
QHash<QString, std::vector<ModelLabel>> loadModelSlots() {
    QHash<QString, std::vector<ModelLabel>> sets;
    const QString suffix = QStringLiteral(".view.json");
    const QDir dir(QStringLiteral(":/qt/qml/HardwarioMonitor/assets/wizard"));
    for (const QString& name : dir.entryList({QLatin1Char('*') + suffix}, QDir::Files)) {
        QFile file(dir.filePath(name));
        if (!file.open(QIODevice::ReadOnly)) {
            qCWarning(lcGui).noquote()
                << "3D model view" << file.fileName() << "could not be read:" << file.errorString();
            continue;
        }
        // One byte more than the bound, so that an over-long file is rejected by the parser.
        const QByteArray json =
            file.read(static_cast<qint64>(hwio::gui::model3d::maxViewFileBytes) + 1);
        const auto view = hwio::gui::model3d::parseViewSpec(
            std::as_bytes(std::span(json.constData(), static_cast<std::size_t>(json.size()))));
        if (!view) {
            qCWarning(lcGui).noquote() << "3D model view" << file.fileName()
                                       << "ignored:" << QString::fromStdString(view.error().detail);
            continue;
        }
        std::vector<ModelLabel> labels;
        labels.reserve(view->labels.size());
        bool known = true;
        for (const auto& anchor : view->labels) {
            const QString id = QString::fromStdString(anchor.id);
            if (WizardViewModel::illustrationLabelText(id).isEmpty()) {
                qCWarning(lcGui).noquote()
                    << "3D model view" << file.fileName() << "ignored: unknown label id" << id;
                known = false;
                break;
            }
            labels.push_back(ModelLabel{.id = id, .highlight = anchor.highlight});
        }
        if (known) {
            sets.emplace(name.chopped(suffix.size()), std::move(labels));
        }
    }
    return sets;
}

const QHash<QString, std::vector<ModelLabel>>& modelSlots() {
    static const QHash<QString, std::vector<ModelLabel>> sets = loadModelSlots();
    return sets;
}

} // namespace

bool WizardViewModel::hasModel(const QString& slot) {
    return !slot.isEmpty() && modelSlots().contains(slot);
}

QVariantList WizardViewModel::modelLabels(const QString& slot) {
    QVariantList labels;
    const auto& sets = modelSlots();
    const auto it = sets.constFind(slot);
    if (it == sets.cend()) {
        return labels;
    }
    for (const ModelLabel& label : *it) {
        labels.append(QVariantMap{{QStringLiteral("id"), label.id},
                                  {QStringLiteral("text"), illustrationLabelText(label.id)},
                                  {QStringLiteral("highlight"), label.highlight}});
    }
    return labels;
}

void WizardViewModel::modelDragged() {
    if (m_modelHintVisible) {
        m_modelHintVisible = false;
        emit modelHintVisibleChanged();
    }
}

std::expected<std::vector<WizardViewModel::IllustrationLabel>, QString>
WizardViewModel::parseIllustrationLabels(const QByteArray& json) {
    if (json.size() > maxIllustrationLabelsFileSize) {
        return std::unexpected(
            QStringLiteral("larger than %1 bytes").arg(maxIllustrationLabelsFileSize));
    }
    QJsonParseError parseError{};
    const QJsonDocument document = QJsonDocument::fromJson(json, &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        return std::unexpected(parseError.errorString());
    }
    const QJsonValue labels = document.object().value(QStringLiteral("labels"));
    if (!document.isObject() || !labels.isArray()) {
        return std::unexpected(QStringLiteral("no \"labels\" array"));
    }
    const QJsonArray array = labels.toArray();
    if (array.size() > maxIllustrationLabels) {
        return std::unexpected(QStringLiteral("more than %1 labels").arg(maxIllustrationLabels));
    }
    std::vector<IllustrationLabel> result;
    result.reserve(static_cast<std::size_t>(array.size()));
    for (const auto& value : array) {
        const QJsonObject object = value.toObject();
        const QString id = object.value(QStringLiteral("id")).toString();
        if (illustrationLabelText(id).isEmpty()) {
            return std::unexpected(QStringLiteral("unknown label id \"%1\"").arg(id));
        }
        const QJsonValue x = object.value(QStringLiteral("x"));
        const QJsonValue y = object.value(QStringLiteral("y"));
        const auto inRange = [](const QJsonValue& v) {
            return v.isDouble() && v.toDouble() >= 0.0 && v.toDouble() <= 1.0;
        };
        if (!inRange(x) || !inRange(y)) {
            return std::unexpected(
                QStringLiteral("label \"%1\": x and y must be numbers from 0 to 1").arg(id));
        }
        const QJsonValue highlight = object.value(QStringLiteral("highlight"));
        if (!highlight.isUndefined() && !highlight.isBool()) {
            return std::unexpected(
                QStringLiteral("label \"%1\": highlight must be true or false").arg(id));
        }
        result.push_back(IllustrationLabel{
            .id = id, .x = x.toDouble(), .y = y.toDouble(), .highlight = highlight.toBool(false)});
    }
    return result;
}

QStringList WizardViewModel::illustrationLabelIds() {
    QStringList ids;
    for (const LabelText& label : labelTexts) {
        ids.append(QString::fromUtf8(label.id.data(), static_cast<qsizetype>(label.id.size())));
    }
    return ids;
}

QString WizardViewModel::illustrationLabelText(const QString& id) {
    for (const LabelText& label : labelTexts) {
        if (id == QLatin1StringView(label.id.data(), static_cast<qsizetype>(label.id.size()))) {
            return QCoreApplication::translate("hwio::gui::Wizard", label.sourceText);
        }
    }
    return {};
}

const QHash<QString, std::vector<WizardViewModel::IllustrationLabel>>&
WizardViewModel::illustrationLabelSets() {
    static const QHash<QString, std::vector<IllustrationLabel>> sets = loadLabelSets();
    return sets;
}

QVariantList WizardViewModel::illustrationLabels(const QString& slot) {
    QVariantList labels;
    const auto& sets = illustrationLabelSets();
    const auto it = sets.constFind(slot);
    if (it == sets.cend()) {
        return labels;
    }
    for (const IllustrationLabel& label : *it) {
        labels.append(QVariantMap{{QStringLiteral("id"), label.id},
                                  {QStringLiteral("text"), illustrationLabelText(label.id)},
                                  {QStringLiteral("x"), label.x},
                                  {QStringLiteral("y"), label.y},
                                  {QStringLiteral("highlight"), label.highlight}});
    }
    return labels;
}

QUrl WizardViewModel::illustrationUrl(const QString& slot, bool dark) {
    if (!slot.isEmpty()) {
        if (dark) {
            if (const QString path = illustrationPath(slot + QStringLiteral("-dark"));
                !path.isEmpty()) {
                return qrcUrl(path);
            }
        }
        if (const QString path = illustrationPath(slot); !path.isEmpty()) {
            return qrcUrl(path);
        }
    }
    return qrcUrl(illustrationPath(QStringLiteral("placeholder")));
}

QStringList WizardViewModel::illustrationSlots() {
    return {QStringLiteral("jlink-usb"),         QStringLiteral("chester-app-cable"),
            QStringLiteral("chester-lte-cable"), QStringLiteral("chester-lrw-cable"),
            QStringLiteral("chester-power"),     QStringLiteral("stm32-swd-cable"),
            QStringLiteral("nrf-swd-cable"),     QStringLiteral("setup-welcome"),
            QStringLiteral("placeholder")};
}

bool WizardViewModel::hasIllustration(const QString& slot) {
    return !slot.isEmpty() && !illustrationPath(slot).isEmpty();
}

void WizardViewModel::onWizardChanged() {
    if (m_closing && !m_wizard.isNull() && busyCancelText().isEmpty()) {
        close(false);
        return;
    }
    emit changed();
}

void WizardViewModel::close(bool completed) {
    if (m_wizard.isNull()) {
        return;
    }
    qCInfo(lcGui).noquote() << "Wizard" << m_wizard->id() << (completed ? "completed" : "closed");
    Wizard* wizard = m_wizard.data();
    if (!m_tabClosing) {
        wizard->aboutToClose();
    }
    wizard->disconnect(this);
    QPointer<DeviceTabViewModel> tab = m_tab;
    if (!m_tab.isNull()) {
        m_tab->disconnect(this);
    }
    m_wizard.clear();
    m_tab.clear();
    m_tabBound = false;
    m_closing = false;
    wizard->deleteLater(); // never inside its own signal
    emit openChanged();
    emit changed();
}

} // namespace hwio::gui
