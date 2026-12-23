#include "LayoutPlanBuilder.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>

namespace a2ui {
namespace {

const QString rowType = QStringLiteral("Row");
const QString columnType = QStringLiteral("Column");

struct Node
{
    QString id;
    QString type;
    QJsonObject props;
    QList<Node> children;
    bool isNew = false;

    bool isLayout() const
    {
        return type == rowType || type == columnType;
    }
};

bool isLayoutType(const QString &type)
{
    return type == rowType || type == columnType;
}

void addDiagnostic(QStringList *diagnostics, const QString &message)
{
    if (diagnostics) {
        diagnostics->append(message);
    }
}

QJsonObject readProps(const QJsonObject &object, bool layout)
{
    QJsonObject props;
    const char *layoutKeys[] = {"gap", "align", "justify", "weight"};
    const char *businessKeys[] = {"weight"};
    if (layout) {
        for (const char *key : layoutKeys) {
            if (object.contains(QLatin1String(key))) {
                props.insert(QLatin1String(key), object.value(QLatin1String(key)));
            }
        }
    } else {
        for (const char *key : businessKeys) {
            if (object.contains(QLatin1String(key))) {
                props.insert(QLatin1String(key), object.value(QLatin1String(key)));
            }
        }
    }
    return props;
}

bool buildNode(const QString &nodeId,
               const QMap<QString, QJsonObject> &nodes,
               QSet<QString> *active,
               Node *result,
               QString *error,
               int depth)
{
    if (depth > 32) {
        *error = QStringLiteral("布局嵌套过深，无法读取");
        return false;
    }
    if (active->contains(nodeId)) {
        *error = QStringLiteral("布局包含循环引用");
        return false;
    }
    if (!nodes.contains(nodeId)) {
        *error = QStringLiteral("布局引用不存在的节点：%1").arg(nodeId);
        return false;
    }
    const QJsonObject object = nodes.value(nodeId);
    const QString type = object.value(QStringLiteral("type")).toString();
    if (type.isEmpty()) {
        *error = QStringLiteral("布局节点缺少类型：%1").arg(nodeId);
        return false;
    }
    active->insert(nodeId);
    result->id = nodeId;
    result->type = type;
    if (isLayoutType(type)) {
        result->props = readProps(object, true);
        const QJsonArray children = object.value(QStringLiteral("children")).toArray();
        for (const QJsonValue &childValue : children) {
            Node child;
            if (!buildNode(childValue.toString(), nodes, active, &child, error, depth + 1)) {
                active->remove(nodeId);
                return false;
            }
            result->children.append(child);
        }
    } else {
        result->props = readProps(object, false);
    }
    active->remove(nodeId);
    return true;
}

bool readSurface(const QByteArray &surfaceJson, Node *root, QString *error)
{
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(surfaceJson, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        *error = QStringLiteral("当前布局不是有效的 JSON");
        return false;
    }
    const QJsonObject object = document.object();
    if (object.value(QStringLiteral("version")).toString() != QStringLiteral("0.1")
            || object.value(QStringLiteral("surfaceId")).toString() != QStringLiteral("main")
            || !object.value(QStringLiteral("nodes")).isArray()) {
        *error = QStringLiteral("当前布局不是有效的 SurfaceSpec");
        return false;
    }
    QMap<QString, QJsonObject> nodes;
    for (const QJsonValue &value : object.value(QStringLiteral("nodes")).toArray()) {
        const QJsonObject node = value.toObject();
        const QString id = node.value(QStringLiteral("id")).toString();
        if (id.isEmpty() || nodes.contains(id)) {
            *error = QStringLiteral("当前布局节点 ID 重复或为空");
            return false;
        }
        nodes.insert(id, node);
    }
    const QString rootId = object.value(QStringLiteral("root")).toString();
    if (rootId.isEmpty() || !nodes.contains(rootId)) {
        *error = QStringLiteral("当前布局缺少有效根节点");
        return false;
    }
    QSet<QString> active;
    if (!buildNode(rootId, nodes, &active, root, error, 0)) {
        return false;
    }
    return true;
}

void writeProps(QJsonObject *object, const QJsonObject &props, bool includeWeight)
{
    for (const QString &key : props.keys()) {
        if (key == QStringLiteral("weight") && !includeWeight) {
            continue;
        }
        object->insert(key, props.value(key));
    }
}

QJsonObject toPlanNode(const Node &node, bool isRoot)
{
    QJsonObject result;
    if (node.isLayout()) {
        result.insert(QStringLiteral("kind"), QStringLiteral("layout"));
        result.insert(QStringLiteral("type"), node.type);
        writeProps(&result, node.props, !isRoot);
        QJsonArray children;
        for (const Node &child : node.children) {
            children.append(toPlanNode(child, false));
        }
        result.insert(QStringLiteral("children"), children);
        return result;
    }
    if (node.isNew) {
        result.insert(QStringLiteral("kind"), QStringLiteral("new"));
        result.insert(QStringLiteral("type"), node.type);
    } else {
        result.insert(QStringLiteral("kind"), QStringLiteral("existing"));
        result.insert(QStringLiteral("id"), node.id);
        result.insert(QStringLiteral("type"), node.type);
    }
    writeProps(&result, node.props, true);
    return result;
}

QJsonObject toPlan(const Node &root)
{
    QJsonObject plan;
    plan.insert(QStringLiteral("version"), QStringLiteral("0.1"));
    plan.insert(QStringLiteral("root"), toPlanNode(root, true));
    return plan;
}

Node makeNewLeaf(const QString &type)
{
    Node leaf;
    leaf.type = type;
    leaf.isNew = true;
    return leaf;
}

const Node *findNode(const Node &node, const QString &id)
{
    if (node.id == id) {
        return &node;
    }
    for (const Node &child : node.children) {
        if (const Node *found = findNode(child, id)) {
            return found;
        }
    }
    return 0;
}

bool findParent(const Node &node, const QString &id, const Node **parent, int *index)
{
    for (int i = 0; i < node.children.size(); ++i) {
        if (node.children.at(i).id == id) {
            *parent = &node;
            *index = i;
            return true;
        }
        if (findParent(node.children.at(i), id, parent, index)) {
            return true;
        }
    }
    return false;
}

bool takeNode(Node *node, const QString &id, Node *taken)
{
    for (int i = 0; i < node->children.size(); ++i) {
        if (node->children.at(i).id == id) {
            *taken = node->children.takeAt(i);
            return true;
        }
        if (takeNode(&node->children[i], id, taken)) {
            return true;
        }
    }
    return false;
}

Node *findMutableNode(Node *node, const QString &id)
{
    if (node->id == id) {
        return node;
    }
    for (int i = 0; i < node->children.size(); ++i) {
        if (Node *found = findMutableNode(&node->children[i], id)) {
            return found;
        }
    }
    return 0;
}

Node emptyLayout(const QString &type)
{
    Node node;
    node.type = type;
    return node;
}

QString orthogonalType(const QString &parentType)
{
    return parentType == rowType ? columnType : rowType;
}

bool removeExistingSource(Node *root, const ComponentDragSource &source,
                          Node *sourceLeaf, QString *diagnostic)
{
    if (root->id == source.id && !root->isLayout()) {
        if (diagnostic) {
            diagnostic->append(QStringLiteral("根业务组件没有可放置的父布局，不能直接移动"));
        }
        return false;
    }
    const Node *found = findNode(*root, source.id);
    if (!found || found->isLayout()) {
        if (diagnostic) {
            diagnostic->append(QStringLiteral("无法找到要移动的业务组件：%1").arg(source.id));
        }
        return false;
    }
    if (!source.type.isEmpty() && found->type != source.type) {
        if (diagnostic) {
            diagnostic->append(QStringLiteral("拖动来源类型与当前组件不一致：%1").arg(source.id));
        }
        return false;
    }
    if (!takeNode(root, source.id, sourceLeaf)) {
        if (diagnostic) {
            diagnostic->append(QStringLiteral("无法从当前布局移除业务组件：%1").arg(source.id));
        }
        return false;
    }
    return true;
}

double distanceToEdge(double value, double lower, double upper, bool leading)
{
    return leading ? value - lower : upper - value;
}

bool resolveLeafTarget(const Node &root, const Node &leaf, const QRectF &rect,
                       const QPointF &position, LayoutDropTarget *target,
                       QString *diagnostic)
{
    const Node *parent = 0;
    int index = -1;
    findParent(root, leaf.id, &parent, &index);
    if (!parent) {
        const double left = distanceToEdge(position.x(), rect.left(), rect.right(), true);
        const double right = distanceToEdge(position.x(), rect.left(), rect.right(), false);
        const double top = distanceToEdge(position.y(), rect.top(), rect.bottom(), true);
        const double bottom = distanceToEdge(position.y(), rect.top(), rect.bottom(), false);
        double best = top;
        target->kind = LayoutDropTarget::WrapLeafBefore;
        target->rootWrapType = columnType;
        if (bottom < best) {
            best = bottom;
            target->kind = LayoutDropTarget::WrapLeafAfter;
            target->rootWrapType = columnType;
        }
        if (left < best) {
            best = left;
            target->kind = LayoutDropTarget::WrapLeafBefore;
            target->rootWrapType = rowType;
        }
        if (right < best) {
            best = right;
            target->kind = LayoutDropTarget::WrapLeafAfter;
            target->rootWrapType = rowType;
        }
        target->nodeId = leaf.id;
        target->contextType = target->rootWrapType;
        return true;
    }

    const double left = distanceToEdge(position.x(), rect.left(), rect.right(), true);
    const double right = distanceToEdge(position.x(), rect.left(), rect.right(), false);
    const double top = distanceToEdge(position.y(), rect.top(), rect.bottom(), true);
    const double bottom = distanceToEdge(position.y(), rect.top(), rect.bottom(), false);
    target->nodeId = leaf.id;
    target->rootWrapType.clear();
    target->contextType = parent->type;
    if (parent->type == rowType) {
        double best = left;
        target->kind = LayoutDropTarget::InsertBeforeLeaf;
        if (right < best) {
            best = right;
            target->kind = LayoutDropTarget::InsertAfterLeaf;
        }
        if (top < best) {
            target->kind = LayoutDropTarget::WrapLeafBefore;
        }
        if (bottom < best) {
            target->kind = LayoutDropTarget::WrapLeafAfter;
        }
    } else {
        double best = top;
        target->kind = LayoutDropTarget::InsertBeforeLeaf;
        if (bottom < best) {
            best = bottom;
            target->kind = LayoutDropTarget::InsertAfterLeaf;
        }
        if (left < best) {
            target->kind = LayoutDropTarget::WrapLeafBefore;
        }
        if (right < best) {
            target->kind = LayoutDropTarget::WrapLeafAfter;
        }
    }
    Q_UNUSED(diagnostic);
    return true;
}

bool collectLeaf(const Node &node, const QMap<QString, QRectF> &nodeRects,
                 const QPointF &position, const Node **bestLeaf, QRectF *bestRect,
                 double *bestArea)
{
    bool found = false;
    if (!node.isLayout()) {
        const auto it = nodeRects.constFind(node.id);
        if (it != nodeRects.constEnd() && it->contains(position)) {
            const double area = it->width() * it->height();
            if (!*bestLeaf || area < *bestArea) {
                *bestLeaf = &node;
                *bestRect = *it;
                *bestArea = area;
                found = true;
            }
        }
        return found;
    }
    for (const Node &child : node.children) {
        if (collectLeaf(child, nodeRects, position, bestLeaf, bestRect, bestArea)) {
            found = true;
        }
    }
    return found;
}

bool collectContainer(const Node &node, const QMap<QString, QRectF> &nodeRects,
                      const QPointF &position, const Node **best, double *bestArea)
{
    bool found = false;
    if (node.isLayout()) {
        const auto it = nodeRects.constFind(node.id);
        if (it != nodeRects.constEnd() && it->contains(position)) {
            const double area = it->width() * it->height();
            if (!*best || area < *bestArea) {
                *best = &node;
                *bestArea = area;
                found = true;
            }
        }
        for (const Node &child : node.children) {
            if (collectContainer(child, nodeRects, position, best, bestArea)) {
                found = true;
            }
        }
    }
    return found;
}

bool validToken(const QString &value)
{
    static const QRegularExpression pattern(QStringLiteral("\\A[A-Za-z][A-Za-z0-9_-]{0,63}\\z"));
    return pattern.match(value).hasMatch();
}

bool supportedBusinessType(const QString &type)
{
    static const QStringList reserved = QStringList()
        << QStringLiteral("Row") << QStringLiteral("Column") << QStringLiteral("Grid")
        << QStringLiteral("Dock") << QStringLiteral("Splitter") << QStringLiteral("Wrap")
        << QStringLiteral("Overlay") << QStringLiteral("Responsive");
    return validToken(type) && !reserved.contains(type);
}

}

QByteArray ComponentDragSource::mimeType()
{
    return QByteArrayLiteral("application/x-a2ui-layout-item");
}

QByteArray ComponentDragSource::encode() const
{
    QJsonObject object;
    object.insert(QStringLiteral("version"), QStringLiteral("0.1"));
    object.insert(QStringLiteral("kind"), kind == NewComponent
                  ? QStringLiteral("new") : QStringLiteral("existing"));
    object.insert(QStringLiteral("type"), type);
    if (kind == ExistingComponent) {
        object.insert(QStringLiteral("id"), id);
    }
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

bool ComponentDragSource::decode(const QByteArray &payload, ComponentDragSource *source,
                                 QString *diagnostic)
{
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(payload, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        if (diagnostic) {
            *diagnostic = QStringLiteral("拖拽数据不是有效的受控格式");
        }
        return false;
    }
    const QJsonObject object = document.object();
    const QString kind = object.value(QStringLiteral("kind")).toString();
    const QString type = object.value(QStringLiteral("type")).toString();
    const QString id = object.value(QStringLiteral("id")).toString();
    const bool isNew = kind == QStringLiteral("new");
    const bool isExisting = kind == QStringLiteral("existing");
    if (object.value(QStringLiteral("version")).toString() != QStringLiteral("0.1")
            || (!isNew && !isExisting) || !supportedBusinessType(type)
            || (isExisting && !validToken(id))) {
        if (diagnostic) {
            *diagnostic = QStringLiteral("拖拽数据缺少受控的组件类型或身份");
        }
        return false;
    }
    const QSet<QString> allowed = isNew
        ? QSet<QString>() << QStringLiteral("version") << QStringLiteral("kind") << QStringLiteral("type")
        : QSet<QString>() << QStringLiteral("version") << QStringLiteral("kind")
                          << QStringLiteral("type") << QStringLiteral("id");
    if (object.keys().size() != allowed.size()) {
        if (diagnostic) {
            *diagnostic = QStringLiteral("拖拽数据包含协议外字段");
        }
        return false;
    }
    for (const QString &key : object.keys()) {
        if (!allowed.contains(key)) {
            if (diagnostic) {
                *diagnostic = QStringLiteral("拖拽数据包含协议外字段");
            }
            return false;
        }
    }
    source->kind = isNew ? NewComponent : ExistingComponent;
    source->type = type;
    source->id = isExisting ? id : QString();
    return true;
}

bool LayoutDropResolver::resolve(const QByteArray &surfaceJson,
                                 const QMap<QString, QRectF> &nodeRects,
                                 const QPointF &position,
                                 const ComponentDragSource &source,
                                 LayoutDropTarget *target,
                                 QString *diagnostic)
{
    Node root;
    QString error;
    if (!readSurface(surfaceJson, &root, &error)) {
        if (diagnostic) {
            *diagnostic = error;
        }
        return false;
    }
    const Node *leaf = 0;
    QRectF leafRect;
    double leafArea = 0.0;
    collectLeaf(root, nodeRects, position, &leaf, &leafRect, &leafArea);
    if (leaf) {
        if (source.kind == ComponentDragSource::ExistingComponent
                && source.id == leaf->id) {
            if (diagnostic) {
                *diagnostic = QStringLiteral("不能将组件放到自身位置");
            }
            return false;
        }
        return resolveLeafTarget(root, *leaf, leafRect, position, target, diagnostic);
    }
    const Node *container = 0;
    double containerArea = 0.0;
    collectContainer(root, nodeRects, position, &container, &containerArea);
    if (!container) {
        if (diagnostic) {
            *diagnostic = QStringLiteral("落点不在当前有效布局区域内");
        }
        return false;
    }
    target->kind = LayoutDropTarget::AppendToContainer;
    target->nodeId = container->id;
    target->rootWrapType.clear();
    target->contextType = container->type;
    return true;
}

QJsonObject LayoutPlanBuilder::planFromSurface(const QByteArray &surfaceJson,
                                              QStringList *diagnostics)
{
    Node root;
    QString error;
    if (!readSurface(surfaceJson, &root, &error)) {
        addDiagnostic(diagnostics, error);
        return QJsonObject();
    }
    return toPlan(root);
}

QJsonObject LayoutPlanBuilder::clickAddPlan(const QByteArray &surfaceJson,
                                            const QString &componentType,
                                            QStringList *diagnostics)
{
    if (!supportedBusinessType(componentType)) {
        addDiagnostic(diagnostics, QStringLiteral("组件类型无效：%1").arg(componentType));
        return QJsonObject();
    }
    Node root;
    QString error;
    if (!readSurface(surfaceJson, &root, &error)) {
        addDiagnostic(diagnostics, error);
        return QJsonObject();
    }
    Node leaf = makeNewLeaf(componentType);
    if (root.isLayout() && root.children.isEmpty()) {
        root.children.append(leaf);
    } else if (root.isLayout() && root.type == columnType) {
        root.children.append(leaf);
    } else {
        Node wrapper;
        wrapper.type = columnType;
        wrapper.children.append(root);
        wrapper.children.append(leaf);
        root = wrapper;
    }
    return toPlan(root);
}

QJsonObject LayoutPlanBuilder::manualEditPlan(const QByteArray &surfaceJson,
                                              const ComponentDragSource &source,
                                              const LayoutDropTarget &target,
                                              QStringList *diagnostics)
{
    Node root;
    QString error;
    if (!readSurface(surfaceJson, &root, &error)) {
        addDiagnostic(diagnostics, error);
        return QJsonObject();
    }
    if (!supportedBusinessType(source.type)) {
        addDiagnostic(diagnostics, QStringLiteral("拖动来源类型无效"));
        return QJsonObject();
    }
    if (source.kind == ComponentDragSource::ExistingComponent
            && !validToken(source.id)) {
        addDiagnostic(diagnostics, QStringLiteral("拖动来源组件身份无效"));
        return QJsonObject();
    }
    if (source.kind == ComponentDragSource::ExistingComponent
            && source.id == target.nodeId) {
        addDiagnostic(diagnostics, QStringLiteral("不能将组件放到自身位置"));
        return QJsonObject();
    }

    Node sourceLeaf;
    if (source.kind == ComponentDragSource::NewComponent) {
        sourceLeaf = makeNewLeaf(source.type);
    } else {
        QString reason;
        if (!removeExistingSource(&root, source, &sourceLeaf, &reason)) {
            addDiagnostic(diagnostics, reason);
            return QJsonObject();
        }
    }

    if (target.kind == LayoutDropTarget::AppendToContainer) {
        Node *container = findMutableNode(&root, target.nodeId);
        if (!container || !container->isLayout()) {
            addDiagnostic(diagnostics, QStringLiteral("落点容器不存在或不是布局容器"));
            return QJsonObject();
        }
        container->children.append(sourceLeaf);
        return toPlan(root);
    }

    const Node *targetNode = findNode(root, target.nodeId);
    if (!targetNode || targetNode->isLayout()) {
        addDiagnostic(diagnostics, QStringLiteral("目标业务组件不存在"));
        return QJsonObject();
    }
    const Node *parent = 0;
    int index = -1;
    findParent(root, target.nodeId, &parent, &index);

    if (target.kind == LayoutDropTarget::InsertBeforeLeaf
            || target.kind == LayoutDropTarget::InsertAfterLeaf) {
        if (!parent) {
            addDiagnostic(diagnostics, QStringLiteral("根业务组件不能作为兄弟插入目标"));
            return QJsonObject();
        }
        Node *mutableParent = findMutableNode(&root, parent->id);
        if (!mutableParent) {
            addDiagnostic(diagnostics, QStringLiteral("无法定位目标组件父容器"));
            return QJsonObject();
        }
        const int insertAt = index + (target.kind == LayoutDropTarget::InsertAfterLeaf ? 1 : 0);
        mutableParent->children.insert(insertAt, sourceLeaf);
        return toPlan(root);
    }

    // WrapLeafBefore / WrapLeafAfter: create an orthogonal container around target.
    Node wrapper;
    if (!parent) {
        wrapper.type = (target.rootWrapType == rowType || target.contextType == rowType)
            ? rowType : columnType;
        Node targetCopy = *findNode(root, target.nodeId);
        targetCopy.props.remove(QStringLiteral("weight"));
        if (target.kind == LayoutDropTarget::WrapLeafBefore) {
            wrapper.children.append(sourceLeaf);
            wrapper.children.append(targetCopy);
        } else {
            wrapper.children.append(targetCopy);
            wrapper.children.append(sourceLeaf);
        }
        root = wrapper;
        return toPlan(root);
    }
    wrapper.type = orthogonalType(parent->type);
    Node *mutableParent = findMutableNode(&root, parent->id);
    if (!mutableParent) {
        addDiagnostic(diagnostics, QStringLiteral("无法定位目标组件父容器"));
        return QJsonObject();
    }
    Node *targetMutable = &mutableParent->children[index];
    if (targetMutable->props.contains(QStringLiteral("weight"))) {
        wrapper.props.insert(QStringLiteral("weight"),
                             targetMutable->props.value(QStringLiteral("weight")));
        targetMutable->props.remove(QStringLiteral("weight"));
    }
    const Node targetCopy = *targetMutable;
    if (target.kind == LayoutDropTarget::WrapLeafBefore) {
        wrapper.children.append(sourceLeaf);
        wrapper.children.append(targetCopy);
    } else {
        wrapper.children.append(targetCopy);
        wrapper.children.append(sourceLeaf);
    }
    mutableParent->children[index] = wrapper;
    return toPlan(root);
}

QJsonObject LayoutPlanBuilder::removeLeafPlan(const QByteArray &surfaceJson,
                                              const QString &leafId,
                                              QStringList *diagnostics)
{
    if (!validToken(leafId)) {
        addDiagnostic(diagnostics, QStringLiteral("要删除的组件身份无效"));
        return QJsonObject();
    }
    Node root;
    QString error;
    if (!readSurface(surfaceJson, &root, &error)) {
        addDiagnostic(diagnostics, error);
        return QJsonObject();
    }
    const Node *found = findNode(root, leafId);
    if (!found || found->isLayout()) {
        addDiagnostic(diagnostics, QStringLiteral("无法找到要删除的业务组件"));
        return QJsonObject();
    }
    if (root.id == leafId && !root.isLayout()) {
        root = emptyLayout(columnType);
        return toPlan(root);
    }
    Node removed;
    if (!takeNode(&root, leafId, &removed)) {
        addDiagnostic(diagnostics, QStringLiteral("无法从布局移除业务组件"));
        return QJsonObject();
    }
    return toPlan(root);
}

QByteArray LayoutPlanBuilder::compactJson(const QJsonObject &object)
{
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

bool LayoutPlanBuilder::plansEqual(const QJsonObject &left, const QJsonObject &right)
{
    return compactJson(left) == compactJson(right);
}

}
