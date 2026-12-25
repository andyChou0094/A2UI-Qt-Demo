#include "ComponentMarketPanel.h"

#include <QComboBox>
#include <QFile>
#include <QFrame>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSet>
#include <QStyle>
#include <QVBoxLayout>

static void initializeMarketResources()
{
    Q_INIT_RESOURCE(theme);
}

namespace a2ui {

namespace {

QString moduleLabelFor(const QString &module)
{
    if (module == QStringLiteral("calculation")) return QStringLiteral("计算记录");
    if (module == QStringLiteral("local_tools")) return QStringLiteral("本地工具");
    if (module == QStringLiteral("monitoring")) return QStringLiteral("环境监测");
    return module;
}

QString displayNameFor(const ComponentCatalog &catalog, const QString &type)
{
    for (const ComponentDescription &component : catalog.components) {
        if (component.type == type) {
            return component.displayName;
        }
    }
    return type;
}

void clearLayout(QLayout *layout)
{
    while (QLayoutItem *item = layout->takeAt(0)) {
        if (QWidget *widget = item->widget()) {
            widget->deleteLater();
        }
        delete item;
    }
}

}

ComponentMarketPanel::ComponentMarketPanel(const ComponentCatalog &catalog,
                                           const SurfaceValidator &validator,
                                           QWidget *parent)
    : QWidget(parent),
      catalog_(catalog),
      validator_(validator),
      searchInput_(new QLineEdit(this)),
      moduleFilter_(new QComboBox(this)),
      statusLabel_(new QLabel(this)),
      scrollArea_(new QScrollArea(this)),
      content_(new QWidget),
      contentLayout_(new QVBoxLayout(content_))
{
    initializeMarketResources();
    setObjectName(QStringLiteral("componentMarketPanel"));
    setAttribute(Qt::WA_StyledBackground, true);

    searchInput_->setObjectName(QStringLiteral("marketSearchInput"));
    searchInput_->setPlaceholderText(QStringLiteral("搜索组件名称、类型或用途"));
    searchInput_->setClearButtonEnabled(true);
    searchInput_->setAccessibleName(QStringLiteral("搜索组件"));
    moduleFilter_->setAccessibleName(QStringLiteral("筛选模块"));
    moduleFilter_->setObjectName(QStringLiteral("marketModuleFilter"));
    moduleFilter_->addItem(QStringLiteral("全部模块"), QString());
    for (const QString &module : catalog_.modules) {
        moduleFilter_->addItem(moduleLabelFor(module), module);
    }
    statusLabel_->setObjectName(QStringLiteral("marketStatusLabel"));
    statusLabel_->setWordWrap(true);
    statusLabel_->setVisible(false);

    content_->setObjectName(QStringLiteral("marketContent"));
    contentLayout_->setContentsMargins(0, 0, 4, 0);
    contentLayout_->setSpacing(8);
    scrollArea_->setObjectName(QStringLiteral("marketScrollArea"));
    scrollArea_->setWidgetResizable(true);
    scrollArea_->setWidget(content_);
    scrollArea_->setFrameShape(QFrame::NoFrame);

    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 6, 0, 6);
    layout->setSpacing(6);
    layout->addWidget(searchInput_);
    layout->addWidget(moduleFilter_);
    layout->addWidget(statusLabel_);
    layout->addWidget(scrollArea_, 1);

    connect(searchInput_, &QLineEdit::textChanged, this, [this](const QString &) {
        rebuildContent();
    });
    connect(moduleFilter_, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int) { rebuildContent(); });

    loadPresets();
    rebuildContent();
}

void ComponentMarketPanel::loadPresets()
{
    presets_.clear();
    presetLoadDiagnostics_.clear();
    QFile indexFile(QStringLiteral(":/a2ui/presets/index.json"));
    if (!indexFile.open(QIODevice::ReadOnly)) {
        presetLoadDiagnostics_.append(QStringLiteral("预设索引资源不可用"));
        return;
    }
    const QJsonDocument indexDocument = QJsonDocument::fromJson(indexFile.readAll());
    const QJsonArray entries = indexDocument.object().value(QStringLiteral("presets")).toArray();
    if (entries.isEmpty()) {
        presetLoadDiagnostics_.append(QStringLiteral("预设索引为空"));
        return;
    }
    const QRegularExpression idPattern(QStringLiteral("\\A[a-z][a-z0-9_]*\\z"));
    QSet<QString> seen;
    for (const QJsonValue &value : entries) {
        const QJsonObject entry = value.toObject();
        const QString id = entry.value(QStringLiteral("id")).toString();
        const QString name = entry.value(QStringLiteral("name")).toString().trimmed();
        const QString description = entry.value(QStringLiteral("description")).toString().trimmed();
        if (!idPattern.match(id).hasMatch() || seen.contains(id)
                || name.isEmpty() || description.isEmpty()) {
            presetLoadDiagnostics_.append(QStringLiteral("预设索引条目无效：%1").arg(id));
            continue;
        }
        seen.insert(id);
        Preset preset;
        preset.id = id;
        preset.name = name;
        preset.description = description;
        QFile surfaceFile(QStringLiteral(":/a2ui/presets/%1.json").arg(id));
        if (!surfaceFile.open(QIODevice::ReadOnly)) {
            preset.diagnostic = QStringLiteral("预设资源缺失");
            presets_.append(preset);
            continue;
        }
        const QByteArray bytes = surfaceFile.readAll();
        const QJsonDocument surfaceDocument = QJsonDocument::fromJson(bytes);
        const QJsonArray nodes = surfaceDocument.object().value(QStringLiteral("nodes")).toArray();
        QSet<QString> seenTypes;
        for (const QJsonValue &nodeValue : nodes) {
            const QString type = nodeValue.toObject().value(QStringLiteral("type")).toString();
            if (type.isEmpty() || type == QStringLiteral("Row") || type == QStringLiteral("Column")) {
                continue;
            }
            if (!seenTypes.contains(type)) {
                seenTypes.insert(type);
                preset.componentTypes.append(type);
                if (!catalog_.multiplicity.contains(type)) {
                    preset.missingTypes.append(type);
                }
            }
        }
        const SurfaceValidationResult validation = validator_.validate(bytes);
        if (!preset.missingTypes.isEmpty()) {
            preset.diagnostic = QStringLiteral("缺少组件：%1")
                .arg(preset.missingTypes.join(QStringLiteral("、")));
        } else if (!validation.isValid) {
            preset.diagnostic = validation.diagnostics.isEmpty()
                ? QStringLiteral("预设未通过校验")
                : validation.diagnostics.first();
        } else {
            preset.available = true;
        }
        presets_.append(preset);
    }
    if (!catalog_.defaultPreset.isEmpty() && !seen.contains(catalog_.defaultPreset)) {
        presetLoadDiagnostics_.append(QStringLiteral("默认预设 ID 不在索引中"));
    }
}

void ComponentMarketPanel::setState(const QByteArray &currentSurface,
                                    bool busy,
                                    bool layoutEditing,
                                    const QString &message)
{
    currentSurface_ = currentSurface;
    busy_ = busy;
    layoutEditing_ = layoutEditing;
    statusMessage_ = message;
    typeCounts_.clear();
    surfaceValid_ = false;
    const QJsonDocument document = QJsonDocument::fromJson(currentSurface_);
    if (document.isObject()
            && document.object().value(QStringLiteral("version")).toString() == QStringLiteral("0.1")
            && document.object().value(QStringLiteral("nodes")).isArray()) {
        surfaceValid_ = true;
        const QJsonArray nodes = document.object().value(QStringLiteral("nodes")).toArray();
        for (const QJsonValue &value : nodes) {
            const QJsonObject node = value.toObject();
            const QString type = node.value(QStringLiteral("type")).toString();
            if (!type.isEmpty() && type != QStringLiteral("Row") && type != QStringLiteral("Column")) {
                typeCounts_[type] = typeCounts_.value(type) + 1;
            }
        }
    }
    QString status = message;
    if (status.isEmpty()) {
        if (busy_) {
            status = QStringLiteral("布局操作进行中，组件市场暂不可操作。");
        } else if (!surfaceValid_) {
            status = QStringLiteral("尚无有效布局，请先应用默认排版或导入文档。");
        } else if (!presetLoadDiagnostics_.isEmpty()) {
            status = presetLoadDiagnostics_.join(QStringLiteral("；"));
        }
    }
    statusLabel_->setText(status);
    statusLabel_->setVisible(!status.isEmpty());
    statusLabel_->setProperty("state", busy_ ? QStringLiteral("busy")
                               : (message.isEmpty() ? QStringLiteral("ready") : QStringLiteral("notice")));
    statusLabel_->style()->unpolish(statusLabel_);
    statusLabel_->style()->polish(statusLabel_);
    rebuildContent();
}

QStringList ComponentMarketPanel::presetIds() const
{
    QStringList ids;
    for (const Preset &preset : presets_) {
        ids.append(preset.id);
    }
    return ids;
}

bool ComponentMarketPanel::presetAvailable(const QString &presetId) const
{
    for (const Preset &preset : presets_) {
        if (preset.id == presetId) {
            return preset.available;
        }
    }
    return false;
}

QLineEdit *ComponentMarketPanel::searchInput() const { return searchInput_; }
QComboBox *ComponentMarketPanel::moduleFilter() const { return moduleFilter_; }
QLabel *ComponentMarketPanel::statusLabel() const { return statusLabel_; }
QScrollArea *ComponentMarketPanel::scrollArea() const { return scrollArea_; }
QWidget *ComponentMarketPanel::contentWidget() const { return content_; }

int ComponentMarketPanel::componentCount(const QString &type) const
{
    return typeCounts_.value(type, 0);
}

bool ComponentMarketPanel::hasValidSurface() const
{
    return surfaceValid_;
}

QString ComponentMarketPanel::moduleLabel(const QString &module) const
{
    return moduleLabelFor(module);
}

void ComponentMarketPanel::rebuildContent()
{
    clearLayout(contentLayout_);
    const QString query = searchInput_->text().trimmed();
    const QString selectedModule = moduleFilter_->currentData().toString();

    const auto matches = [query, selectedModule](const ComponentDescription &component) {
        if (!selectedModule.isEmpty() && component.module != selectedModule) {
            return false;
        }
        if (query.isEmpty()) {
            return true;
        }
        return component.displayName.contains(query, Qt::CaseInsensitive)
            || component.type.contains(query, Qt::CaseInsensitive)
            || component.description.contains(query, Qt::CaseInsensitive)
            || component.module.contains(query, Qt::CaseInsensitive);
    };

    int visibleComponents = 0;
    for (const QString &module : catalog_.modules) {
        if (!selectedModule.isEmpty() && module != selectedModule) {
            continue;
        }
        QList<const ComponentDescription *> moduleComponents;
        for (const ComponentDescription &component : catalog_.components) {
            if (component.module == module && matches(component)) {
                moduleComponents.append(&component);
            }
        }
        if (moduleComponents.isEmpty()) {
            continue;
        }
        QLabel *moduleTitle = new QLabel(moduleLabel(module), content_);
        moduleTitle->setObjectName(QStringLiteral("marketModuleTitle"));
        contentLayout_->addWidget(moduleTitle);
        for (const ComponentDescription *component : moduleComponents) {
            const int count = component->multiple ? 0 : componentCount(component->type);
            const bool singlePresent = !component->multiple && count > 0;
            const bool canAdd = surfaceValid_ && !busy_ && !singlePresent;
            QFrame *card = new QFrame(content_);
            card->setObjectName(QStringLiteral("marketComponentCard"));
            card->setProperty("componentType", component->type);
            QVBoxLayout *cardLayout = new QVBoxLayout(card);
            cardLayout->setContentsMargins(12, 10, 12, 10);
            cardLayout->setSpacing(6);

            QHBoxLayout *header = new QHBoxLayout;
            QLabel *name = new QLabel(component->displayName, card);
            name->setObjectName(QStringLiteral("marketComponentName"));
            QLabel *state = new QLabel(card);
            state->setObjectName(QStringLiteral("marketComponentState"));
            if (busy_) {
                state->setText(QStringLiteral("操作进行中"));
            } else if (singlePresent) {
                state->setText(QStringLiteral("已添加 · 单实例"));
            } else if (component->multiple) {
                state->setText(QStringLiteral("支持多实例"));
            } else {
                state->setText(QStringLiteral("单实例"));
            }
            header->addWidget(name, 1);
            header->addWidget(state);
            cardLayout->addLayout(header);

            QLabel *identity = new QLabel(QStringLiteral("%1 · v%2").arg(component->type, component->version), card);
            identity->setWordWrap(true);
            identity->setObjectName(QStringLiteral("marketComponentType"));
            cardLayout->addWidget(identity);

            QLabel *description = new QLabel(component->description, card);
            description->setObjectName(QStringLiteral("marketComponentDescription"));
            description->setWordWrap(true);
            cardLayout->addWidget(description);

            QHBoxLayout *actions = new QHBoxLayout;
            QPushButton *addButton = new QPushButton(QStringLiteral("添加"), card);
            addButton->setObjectName(QStringLiteral("marketAddButton"));
            addButton->setProperty("primary", true);
            addButton->setProperty("componentType", component->type);
            addButton->setEnabled(canAdd);
            if (!surfaceValid_ && !busy_) {
                addButton->setToolTip(QStringLiteral("请先应用一个有效布局"));
            } else if (singlePresent) {
                addButton->setToolTip(QStringLiteral("该组件为单实例，请先移除已有组件"));
            }
            QPushButton *dragButton = new QPushButton(QStringLiteral("拖拽"), card);
            dragButton->setObjectName(QStringLiteral("marketDragButton"));
            dragButton->setProperty("componentType", component->type);
            dragButton->setEnabled(canAdd && layoutEditing_);
            dragButton->setToolTip(layoutEditing_
                ? QStringLiteral("按住拖到工作台中的目标位置")
                : QStringLiteral("开启布局编辑后可从市场拖入组件"));
            actions->addWidget(addButton, 1);
            actions->addWidget(dragButton, 1);
            cardLayout->addLayout(actions);

            connect(addButton, &QPushButton::clicked, this, [this, component]() {
                emit addRequested(component->type);
            });
            connect(dragButton, &QPushButton::pressed, this, [this, component, dragButton]() {
                emit dragRequested(component->type, dragButton);
            });
            contentLayout_->addWidget(card);
            ++visibleComponents;
        }
    }

    if (visibleComponents == 0) {
        QLabel *empty = new QLabel(catalog_.modules.isEmpty()
            ? QStringLiteral("当前未启用任何业务组件。")
            : QStringLiteral("没有匹配的组件。"), content_);
        empty->setObjectName(QStringLiteral("marketEmptyState"));
        empty->setWordWrap(true);
        contentLayout_->addWidget(empty);
    }

    rebuildPresets();
    contentLayout_->addStretch(1);
}

void ComponentMarketPanel::rebuildPresets()
{
    QLabel *title = new QLabel(QStringLiteral("可信布局预设"), content_);
    title->setObjectName(QStringLiteral("marketSectionTitle"));
    contentLayout_->addWidget(title);
    QLabel *note = new QLabel(
        QStringLiteral("应用预设会替换当前布局；空白预设会移除现有业务组件。"), content_);
    note->setObjectName(QStringLiteral("marketPresetNote"));
    note->setWordWrap(true);
    contentLayout_->addWidget(note);

    for (const Preset &preset : presets_) {
        QFrame *card = new QFrame(content_);
        card->setObjectName(QStringLiteral("marketPresetCard"));
        card->setProperty("presetId", preset.id);
        QVBoxLayout *cardLayout = new QVBoxLayout(card);
        cardLayout->setContentsMargins(12, 10, 12, 10);
        cardLayout->setSpacing(6);
        QHBoxLayout *header = new QHBoxLayout;
        QLabel *name = new QLabel(preset.name, card);
        name->setObjectName(QStringLiteral("marketPresetName"));
        QLabel *state = new QLabel(card);
        state->setWordWrap(true);
        state->setObjectName(QStringLiteral("marketPresetState"));
        state->setText(preset.available ? QStringLiteral("可应用")
                                        : (preset.diagnostic.isEmpty() ? QStringLiteral("不可用")
                                                                       : preset.diagnostic));
        header->addWidget(name, 1);
        cardLayout->addLayout(header);
        QLabel *idLabel = new QLabel(preset.id, card);
        idLabel->setObjectName(QStringLiteral("marketPresetType"));
        cardLayout->addWidget(idLabel);
        QLabel *description = new QLabel(preset.description, card);
        description->setObjectName(QStringLiteral("marketPresetDescription"));
        description->setWordWrap(true);
        cardLayout->addWidget(description);
        QStringList names;
        if (preset.componentTypes.isEmpty()) {
            names.append(QStringLiteral("空布局"));
        } else {
            for (const QString &type : preset.componentTypes) {
                names.append(displayNameFor(catalog_, type));
            }
        }
        QLabel *components = new QLabel(QStringLiteral("包含：%1").arg(names.join(QStringLiteral("、"))), card);
        components->setObjectName(QStringLiteral("marketPresetComponents"));
        components->setWordWrap(true);
        cardLayout->addWidget(components);
        cardLayout->addWidget(state);
        QPushButton *apply = new QPushButton(QStringLiteral("应用预设"), card);
        apply->setObjectName(QStringLiteral("presetApplyButton"));
        apply->setProperty("presetId", preset.id);
        apply->setProperty("primary", true);
        apply->setEnabled(preset.available && !busy_ && surfaceValid_);
        if (!preset.available) {
            apply->setToolTip(preset.diagnostic);
        } else if (!busy_ && !surfaceValid_) {
            apply->setToolTip(QStringLiteral("请先应用一个有效布局"));
        }
        connect(apply, &QPushButton::clicked, this, [this, preset]() {
            emit presetApplyRequested(preset.id);
        });
        cardLayout->addWidget(apply);
        contentLayout_->addWidget(card);
    }
}

}
