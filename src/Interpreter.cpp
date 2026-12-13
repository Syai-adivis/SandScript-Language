#include "Interpreter.h"
#include <regex>

#ifdef SAND_ENABLE_QT_WIDGETS
SandQtSignalRelay::SandQtSignalRelay(
    std::function<void(const std::vector<RuntimeVal> &)> callback, QObject *parent)
    : QObject(parent), callback(std::move(callback)) {}

void SandQtSignalRelay::dispatch(std::vector<RuntimeVal> arguments)
{
    callback(arguments);
}

void SandQtSignalRelay::relay() { dispatch({}); }
void SandQtSignalRelay::relayBool(bool value) { dispatch({RuntimeVal(BigDecimal(value ? 1 : 0))}); }
void SandQtSignalRelay::relayInt(int value) { dispatch({RuntimeVal(BigDecimal(value))}); }
void SandQtSignalRelay::relayDouble(double value)
{
    dispatch({RuntimeVal(BigDecimal(QString::number(value, 'g', 15).toStdString()))});
}
void SandQtSignalRelay::relayString(const QString &value) { dispatch({RuntimeVal(value.toStdString())}); }
void SandQtSignalRelay::relayByteArray(const QByteArray &value) { dispatch({RuntimeVal(value.toStdString())}); }
void SandQtSignalRelay::relayStringList(const QStringList &value)
{
    Array items;
    for (const auto &item : value)
        items.emplace_back(item.toStdString());
    dispatch({RuntimeVal(std::move(items))});
}
void SandQtSignalRelay::relayVariant(const QVariant &value)
{
    dispatch({qt_widget_runtime_detail::fromVariant(value)});
}
void SandQtSignalRelay::relayDate(const QDate &value)
{
    dispatch({RuntimeVal(value.toString(Qt::ISODate).toStdString())});
}
void SandQtSignalRelay::relayTime(const QTime &value)
{
    dispatch({RuntimeVal(value.toString(Qt::ISODateWithMs).toStdString())});
}
void SandQtSignalRelay::relayDateTime(const QDateTime &value)
{
    dispatch({RuntimeVal(value.toString(Qt::ISODateWithMs).toStdString())});
}
void SandQtSignalRelay::relayFont(const QFont &value)
{
    dispatch({qt_widget_runtime_detail::fromVariant(QVariant::fromValue(value))});
}
void SandQtSignalRelay::relayKeySequence(const QKeySequence &value)
{
    dispatch({RuntimeVal(value.toString(QKeySequence::PortableText).toStdString())});
}
void SandQtSignalRelay::relayModelIndex(const QModelIndex &value)
{
    dispatch({RuntimeVal(Array{RuntimeVal(BigDecimal(value.row())),
                               RuntimeVal(BigDecimal(value.column())),
                               RuntimeVal(value.data().toString().toStdString())})});
}
void SandQtSignalRelay::relayTwoInts(int first, int second)
{
    dispatch({RuntimeVal(BigDecimal(first)), RuntimeVal(BigDecimal(second))});
}
void SandQtSignalRelay::relayTwoStrings(const QString &first, const QString &second)
{
    dispatch({RuntimeVal(first.toStdString()), RuntimeVal(second.toStdString())});
}
void SandQtSignalRelay::relayFourInts(int first, int second, int third, int fourth)
{
    dispatch({RuntimeVal(BigDecimal(first)), RuntimeVal(BigDecimal(second)),
              RuntimeVal(BigDecimal(third)), RuntimeVal(BigDecimal(fourth))});
}
void SandQtSignalRelay::relayTwoModelIndexes(const QModelIndex &first, const QModelIndex &second)
{
    dispatch({RuntimeVal(Array{RuntimeVal(BigDecimal(first.row())),
                               RuntimeVal(BigDecimal(first.column())),
                               RuntimeVal(first.data().toString().toStdString())}),
              RuntimeVal(Array{RuntimeVal(BigDecimal(second.row())),
                               RuntimeVal(BigDecimal(second.column())),
                               RuntimeVal(second.data().toString().toStdString())})});
}

std::unique_ptr<ASTNode> Interpreter::cloneWidgetExpr(const ASTNode *node)
{
    auto clone = std::make_unique<ASTNode>(node->kind);
    clone->val = node->val;
    clone->val2 = node->val2;
    clone->val3 = node->val3;
    clone->line = node->line;
    clone->literal = node->literal.clone();
    for (const auto &child : node->children)
        clone->children.push_back(cloneWidgetExpr(child.get()));
    return clone;
}

void Interpreter::collectWidgetDependencies(
    const ASTNode *node,
    std::vector<std::pair<std::string, std::string>> &dependencies)
{
    if (node->kind == ASTNode::MEMBER_ACCESS && !node->children.empty() &&
        node->children[0]->kind == ASTNode::VAR &&
        widgetIdentifiers.find(node->children[0]->val) != widgetIdentifiers.end())
    {
        dependencies.emplace_back(node->children[0]->val, node->val);
    }
    for (const auto &child : node->children)
        collectWidgetDependencies(child.get(), dependencies);
}

void Interpreter::collectVariableDependencies(const ASTNode *node,
                                              std::vector<std::string> &dependencies)
{
    if (node->kind == ASTNode::VAR && node->val != "self" && node->val != "super" &&
        widgetIdentifiers.find(node->val) == widgetIdentifiers.end())
    {
        dependencies.push_back(node->val);
    }
    for (const auto &child : node->children)
        collectVariableDependencies(child.get(), dependencies);
}

void Interpreter::trackWidgetVariableDependencies(const ASTNode *expression, QWidget *target,
                                                  const std::string &targetProperty, Scope *scope)
{
    std::vector<std::string> dependencies;
    collectVariableDependencies(expression, dependencies);
    std::sort(dependencies.begin(), dependencies.end());
    dependencies.erase(std::unique(dependencies.begin(), dependencies.end()), dependencies.end());
    if (dependencies.empty())
        return;

    const std::shared_ptr<ASTNode> retainedExpression(cloneWidgetExpr(expression).release());
    const QPointer<QWidget> targetGuard(target);
    const std::weak_ptr<void> scopeLifetime = scope->lifetime;
    for (const auto &dependency : dependencies)
    {
        scope->observe(dependency,
                       [this, retainedExpression, targetGuard, targetProperty, scope, scopeLifetime]()
                       {
                           if (!targetGuard || scopeLifetime.expired())
                               return;
                           EvalFrame updateFrame = EvalFrame::make_expr_frame();
                           RuntimeVal updated = eval(retainedExpression.get(), scope, updateFrame);
                           qtWidgetRuntime.setProperty(targetGuard, targetProperty, updated);
                       });
    }
}
#endif

RuntimeVal *Interpreter::get_lvalue(RuntimeVal &root, ASTNode *idx_node, Scope *scope, EvalFrame &expr_frame, size_t line)
{
    auto *arr_ptr = root.as_array();
    if (arr_ptr != nullptr)
    {
        auto idxv = eval(idx_node->children[0].get(), scope, expr_frame);
        auto *num_ptr = idxv.as_num();
        if (!num_ptr)
        {
            Console::setColor(Console::Color::Red);
            std::cerr << "[" << line << "] Runtime error: array index must be number\n";
            Console::setColor(Console::Color::Reset);
            return nullptr;
        }
        size_t i;
        if (!safe_to_size_t(num_ptr->value, i))
        {
            Console::setColor(Console::Color::Red);
            std::cerr << "[" << line << "] Runtime error: invalid index value (must be non‑negative small integer)\n";
            Console::setColor(Console::Color::Reset);
            return nullptr;
        }
        if (i >= arr_ptr->value.size())
        {
            Console::setColor(Console::Color::Red);
            std::cerr << "[" << line << "] Runtime error: array index out of bounds\n";
            Console::setColor(Console::Color::Reset);
            return nullptr;
        }
        return &arr_ptr->value[i];
    }
    auto *dict_ptr = root.as_dict();
    if (dict_ptr != nullptr)
    {
        auto idxv = eval(idx_node->children[0].get(), scope, expr_frame);
        auto it = map_find_const(dict_ptr->value, idxv);
        if (it == dict_ptr->value.end())
        {
            Console::setColor(Console::Color::Red);
            std::cerr << "[" << line << "] Runtime error: dict key not found\n";
            Console::setColor(Console::Color::Reset);
            return nullptr;
        }
        return &it->second;
    }
    Console::setColor(Console::Color::Red);
    std::cerr << "[" << line << "] Runtime error: cannot index‑assign non‑array/non‑dict\n";
    Console::setColor(Console::Color::Reset);
    return nullptr;
}

FuncT *Interpreter::lookup_instance_method(ClassMeta *meta, const std::string &name)
{
    if (!meta)
        return nullptr;
    auto it = meta->instance_methods.find(name);
    if (it != meta->instance_methods.end())
    {
        return &it->second;
    }
    if (meta->super_meta)
    {
        return lookup_instance_method(meta->super_meta.get(), name);
    }
    return nullptr;
}

FuncT *Interpreter::lookup_instance_method_from(ClassMeta *start_meta, const std::string &name)
{
    ClassMeta *cur = start_meta;
    while (cur != nullptr)
    {
        auto it = cur->instance_methods.find(name);
        if (it != cur->instance_methods.end())
        {
            return &it->second;
        }
        cur = cur->super_meta.get();
    }
    return nullptr;
}

FuncT *Interpreter::lookup_static_method(ClassMeta *meta, const std::string &name)
{
    if (!meta)
        return nullptr;
    auto it = meta->static_methods.find(name);
    if (it != meta->static_methods.end())
    {
        return &it->second;
    }
    if (meta->super_meta)
    {
        return lookup_static_method(meta->super_meta.get(), name);
    }
    return nullptr;
}

std::shared_ptr<ClassMeta> Interpreter::resolve_superclass(const std::string &super_name, Scope *scope, size_t line)
{
    if (super_name.empty())
        return nullptr;
    RuntimeVal *super_val = scope->get(super_name);
    if (!super_val)
    {
        Console::setColor(Console::Color::Red);
        std::cerr << "[" << line << "] Runtime error: super class '" << super_name << "' not defined\n";
        Console::setColor(Console::Color::Reset);
        return nullptr;
    }
    auto *super_meta_ptr = super_val->as_classmeta();
    if (!super_meta_ptr)
    {
        Console::setColor(Console::Color::Red);
        std::cerr << "[" << line << "] Runtime error: '" << super_name << "' is not a class\n";
        Console::setColor(Console::Color::Reset);
        return nullptr;
    }
    return super_meta_ptr->value;
}

void Interpreter::import_file(const std::string &path, const std::vector<std::string> &names,
                              bool selective, Scope *target)
{
    std::ifstream fin(path);
    if (!fin.is_open())
    {
        if (selective)
            throw std::runtime_error("cannot open file " + path);
        Console::setColor(Console::Color::Red);
        std::cerr << "Import error: cannot open file " << path << "\n";
        Console::setColor(Console::Color::Reset);
        return;
    }
    std::stringstream buf;
    buf << fin.rdbuf();
    fin.close();
    auto ast = parse_source(buf.str());
    EvalFrame subframe;
    if (!selective)
    {
        eval(ast.get(), &global, subframe);
        importedModules.push_back(std::move(ast));
        return;
    }

    Scope moduleScope(&global);
    moduleScope.isolateWrites = true;
    eval(ast.get(), &moduleScope, subframe);
    for (const auto &name : names)
    {
        auto it = moduleScope.vars.find(name);
        if (it == moduleScope.vars.end())
            throw std::runtime_error("module '" + path + "' has no top-level declaration named '" + name + "'");
        target->set(name, it->second.clone());
    }
    importedModules.push_back(std::move(ast));
}

RuntimeVal Interpreter::invokeFunction(const FuncT &function, Scope *parent,
                                      const std::vector<RuntimeVal> &arguments)
{
    if (!function.second)
        throw std::runtime_error("cannot invoke a function without an implementation");

    Scope callScope(parent);
    size_t argumentIndex = 0;
    bool hasVariadic = false;
    for (const auto &parameter : function.first)
    {
        if (parameter.name.rfind("...", 0) == 0)
        {
            hasVariadic = true;
            Array rest;
            while (argumentIndex < arguments.size())
                rest.push_back(arguments[argumentIndex++].clone());
            callScope.set(parameter.name.substr(3), RuntimeVal(std::move(rest)));
        }
        else if (argumentIndex < arguments.size())
            callScope.set(parameter.name, arguments[argumentIndex++].clone());
        else if (parameter.default_expr)
        {
            EvalFrame defaultFrame = EvalFrame::make_expr_frame();
            callScope.set(parameter.name, eval(parameter.default_expr, &callScope, defaultFrame));
        }
        else
            throw std::runtime_error("slot is missing argument '" + parameter.name + "'");
    }
    if (argumentIndex < arguments.size() && !hasVariadic)
        throw std::runtime_error("slot received more arguments than it declares");

    EvalFrame callFrame;
    eval(function.second, &callScope, callFrame);
    return std::move(callFrame.ret_val);
}

RuntimeVal Interpreter::eval(ASTNode *node, Scope *scope, EvalFrame &frame)
{

    if (worker_cancelled(scope))
        return RuntimeVal();

    if (frame.break_flag || frame.continue_flag)
        return RuntimeVal();

    if (isExit)
        return RuntimeVal();

    size_t ln = node->line;
    try
    {
        switch (node->kind)
        {
        case ASTNode::PROGRAM:
        {
            RuntimeVal res;
            for (auto &c : node->children)
            {
                res = eval(c.get(), scope, frame);
                if (frame.has_return || frame.break_flag || frame.continue_flag)
                {
                    break;
                }
            }
            return res;
        }
        case ASTNode::FORWARD_DECL:
        {
            if (node->val.rfind("func:", 0) == 0)
            {
                std::string name = node->val.substr(5);
                std::vector<FuncParamInfo> params;
                for (const auto &param : node->children)
                {
                    FuncParamInfo info;
                    info.name = param->children[0]->val;
                    info.type = param->val2;
                    if (param->children.size() >= 2)
                        info.default_expr = param->children[1].get();
                    params.push_back(std::move(info));
                }
                scope->set(name, RuntimeVal(std::make_pair(std::move(params), static_cast<ASTNode *>(nullptr))));
            }
            else if (node->val.rfind("class:", 0) == 0)
            {
                std::string name = node->val.substr(6);
                auto meta = std::make_shared<ClassMeta>();
                meta->name = name;
                meta->super_class_name = node->val2;
                meta->super_meta = resolve_superclass(node->val2, scope, node->line);
                scope->set(name, RuntimeVal(std::move(meta)));
            }
            return RuntimeVal();
        }
#ifdef SAND_ENABLE_QT_WIDGETS
        case ASTNode::WIDGET_CLASS_DEF:
        {
            widgetClasses[node->val] = node;
            return RuntimeVal();
        }
        case ASTNode::WIDGET_DECL:
        {
            QWidget *parent = widgetStack.empty() ? nullptr : widgetStack.back();
            std::string widgetType = node->val;
            ASTNode *widgetClass = nullptr;
            auto classIt = widgetClasses.find(widgetType);
            if (classIt != widgetClasses.end())
                widgetClass = classIt->second;
            if (widgetClass)
                widgetType = widgetClass->val2.empty() ? "Widget" : widgetClass->val2;
            QWidget *widget = qtWidgetRuntime.createWidget(widgetType, parent);
            widgetStack.push_back(widget);
            try
            {
                if (widgetClass)
                {
                    for (const auto &exported : widgetClass->children)
                    {
                        if (exported->kind == ASTNode::WIDGET_EXPORT_PROP)
                        {
                            EvalFrame propertyFrame = EvalFrame::make_expr_frame();
                            RuntimeVal value = eval(exported->children[0].get(), scope, propertyFrame);
                            qtWidgetRuntime.setProperty(widget, exported->val, value);
                            trackWidgetVariableDependencies(exported->children[0].get(), widget,
                                                            exported->val, scope);
                        }
                        else if (exported->kind == ASTNode::WIDGET_EXPORT_WIDGET)
                        {
                            QWidget *exportedWidget = qtWidgetRuntime.createWidget("Widget", widget);
                            widgetIdentifiers[exported->val] = exportedWidget;
                            widgetStack.push_back(exportedWidget);
                            for (const auto &child : exported->children)
                                eval(child.get(), scope, frame);
                            widgetStack.pop_back();
                        }
                    }
                }
                for (auto &child : node->children)
                {
                    if (child->kind == ASTNode::WIDGET_PROP)
                    {
                        if (child->val == "Ident")
                        {
                            if (child->children.empty() || child->children[0]->kind != ASTNode::VAR)
                                throw std::runtime_error("widget Ident must be assigned a bare identifier");
                            widgetIdentifiers[child->children[0]->val] = widget;
                            continue;
                        }

                        EvalFrame propertyFrame = EvalFrame::make_expr_frame();
                        RuntimeVal value = eval(child->children[0].get(), scope, propertyFrame);
                        qtWidgetRuntime.setProperty(widget, child->val, value);

                        trackWidgetVariableDependencies(child->children[0].get(), widget, child->val, scope);

                        std::vector<std::pair<std::string, std::string>> dependencies;
                        collectWidgetDependencies(child->children[0].get(), dependencies);
                        std::sort(dependencies.begin(), dependencies.end());
                        dependencies.erase(std::unique(dependencies.begin(), dependencies.end()), dependencies.end());
                        for (const auto &dependency : dependencies)
                        {
                            auto source = widgetIdentifiers.find(dependency.first);
                            if (source == widgetIdentifiers.end() || source->second.isNull())
                                throw std::runtime_error("unknown widget identifier '" + dependency.first + "'");

                            const std::shared_ptr<ASTNode> expression(
                                cloneWidgetExpr(child->children[0].get()).release());
                            const std::string targetProperty = child->val;
                            QPointer<QWidget> target = widget;
                            Scope *propertyScope = scope;
                            const std::weak_ptr<void> scopeLifetime = scope->lifetime;
                            qtWidgetRuntime.trackDependency(
                                source->second,
                                dependency.second,
                                [this, expression, target, targetProperty, propertyScope, scopeLifetime]()
                                {
                                    if (!target || scopeLifetime.expired())
                                        return;
                                    EvalFrame updateFrame = EvalFrame::make_expr_frame();
                                    RuntimeVal updated = eval(expression.get(), propertyScope, updateFrame);
                                    qtWidgetRuntime.setProperty(target, targetProperty, updated);
                                });
                        }
                    }
                    else
                    {
                        eval(child.get(), scope, frame);
                    }
                }
            }
            catch (...)
            {
                widgetStack.pop_back();
                throw;
            }
            widgetStack.pop_back();
            if (parent)
                qtWidgetRuntime.addTabPage(parent, widget);
            if (!parent)
                qtWidgetRuntime.show(widget);
            return RuntimeVal();
        }
        case ASTNode::WIDGET_PROP:
            throw std::runtime_error("widget property used outside a widget declaration");
#endif
        case ASTNode::IMPORT:
        {
            std::vector<std::string> names;
            names.reserve(node->children.size());
            for (const auto &child : node->children)
                names.push_back(child->val);
            import_file(node->val, names, node->val2 == "selective", scope);
            return RuntimeVal();
        }
        case ASTNode::LIT_NUM:
        {
            const auto *numlit = node->literal.as_num();
            return RuntimeVal(numlit->value);
        }
        case ASTNode::LIT_STR:
        {
            const auto *strlit = node->literal.as_str();
            return RuntimeVal(strlit->value);
        }
        case ASTNode::LIT_REGEX:
            return RuntimeVal(node->val);
        case ASTNode::LIT_NULL:
            return RuntimeVal();
        case ASTNode::VAR:
        {
            auto p = scope->get(node->val);
            if (!p)
            {
                Console::setColor(Console::Color::Red);
                std::cerr << "[" << ln << "] Runtime error: undefined variable: " << node->val << "\n";
                Console::setColor(Console::Color::Reset);
                return RuntimeVal();
            }
            return p->clone();
        }
        case ASTNode::NAMESPACE_DEF:
        {
            std::string ns_name = node->val;
            size_t ln = node->line;
            auto ns_obj = std::make_shared<ObjectInstance>(nullptr, std::unordered_map<std::string, RuntimeVal>{});
            RuntimeVal ns_val(ns_obj);
            Scope ns_scope(scope);
            EvalFrame ns_frame = frame.make_child();
            for (auto &stmt : node->children)
            {
                ASTNode *s = stmt.get();
                if (s->kind == ASTNode::ASSIGN)
                {
                    EvalFrame ef = EvalFrame::make_expr_frame();
                    auto val = eval(s->children[0].get(), &ns_scope, ef);
                    std::string ident = s->val;
                    ns_obj->members[ident] = std::move(val);
                    continue;
                }
                if (s->kind == ASTNode::FUNC_DEF)
                {
                    std::string fname = s->val;
                    std::vector<FuncParamInfo> paramsInfo;
                    size_t paramCnt = s->children.size() - 1;
                    for (size_t i = 0; i < paramCnt; ++i)
                    {
                        ASTNode *pd = s->children[i].get();
                        FuncParamInfo pi;
                        pi.name = pd->children[0]->val;
                        pi.type = pd->val2;
                        if (pd->children.size() >= 2)
                        {
                            pi.default_expr = pd->children[1].get();
                        }
                        paramsInfo.push_back(std::move(pi));
                    }
                    ASTNode *body = s->children.back().get();
                    FuncT ft = std::make_pair(std::move(paramsInfo), body);
                    ns_obj->members[fname] = RuntimeVal(std::move(ft), s->val2 == "worker");
                    continue;
                }
                if (s->kind == ASTNode::CLASS_DEF)
                {
                    auto meta = std::make_shared<ClassMeta>();
                    meta->name = s->val;
                    meta->super_class_name = s->val2;
                    meta->super_meta = resolve_superclass(meta->super_class_name, &ns_scope, s->line);
                    for (auto &child : s->children)
                    {
                        if (child->kind != ASTNode::FUNC_DEF)
                            continue;
                        std::string tag = child->val;
                        auto sep = tag.find('|');
                        std::string fname = tag.substr(0, sep);
                        std::string mode = tag.substr(sep + 1);
                        FuncT ft;
                        std::vector<FuncParamInfo> paramsInfo;
                        size_t paramCnt = child->children.size() - 1;
                        for (size_t i = 0; i < paramCnt; ++i)
                        {
                            ASTNode *pd = child->children[i].get();
                            FuncParamInfo pi;
                            pi.name = pd->children[0]->val;
                            pi.type = pd->val2;
                            if (pd->children.size() >= 2)
                            {
                                pi.default_expr = pd->children[1].get();
                            }
                            paramsInfo.push_back(std::move(pi));
                        }
                        ASTNode *body = child->children.back().get();
                        ft = std::make_pair(std::move(paramsInfo), body);
                        if (mode == "instance")
                        {
                            meta->instance_methods[fname] = ft;
                        }
                        else if (mode == "static")
                        {
                            meta->static_methods[fname] = ft;
                        }
                    }
                    std::string cls_name = s->val;
                    ns_obj->members[cls_name] = RuntimeVal(meta);
                    ns_scope.set(cls_name, RuntimeVal(meta));
                    continue;
                }
                eval(s, &ns_scope, ns_frame);
                if (ns_frame.has_return || ns_frame.break_flag || ns_frame.continue_flag)
                    break;
            }
            scope->set(ns_name, std::move(ns_val));
            return RuntimeVal();
        }
        case ASTNode::ASSIGN:
        {
            EvalFrame expr_frame = EvalFrame::make_expr_frame();
            auto v = eval(node->children[0].get(), scope, expr_frame);
            scope->set(node->val, std::move(v));
            return RuntimeVal();
        }
        case ASTNode::INDEX_ASSIGN:
        {
            auto base_p = scope->get(node->val);
            if (!base_p)
            {
                Console::setColor(Console::Color::Red);
                std::cerr << "[" << ln << "] Runtime error: undefined variable: " << node->val << "\n";
                Console::setColor(Console::Color::Reset);
                return RuntimeVal();
            }
            EvalFrame idx_frame = EvalFrame::make_expr_frame();
            RuntimeVal *lv = get_lvalue(*base_p, node->children[0].get(), scope, idx_frame, ln);
            if (!lv)
                return RuntimeVal();

            EvalFrame rhs_frame = EvalFrame::make_expr_frame();
            auto new_val = eval(node->children[1].get(), scope, rhs_frame);
            *lv = std::move(new_val);
            scope->notifyVariable(node->val);
            return RuntimeVal();
        }
        case ASTNode::MEMBER_ASSIGN:
        {
#ifdef SAND_ENABLE_QT_WIDGETS
            if (!node->children.empty() && node->children[0]->kind == ASTNode::VAR)
            {
                if (QWidget *widget = resolveWidgetIdentifier(node->children[0]->val))
                {
                    EvalFrame rhs_frame = EvalFrame::make_expr_frame();
                    auto rhs_val = eval(node->children[1].get(), scope, rhs_frame);
                    qtWidgetRuntime.setProperty(widget, node->val, rhs_val);
                    return RuntimeVal();
                }
            }
#endif
            EvalFrame base_frame = EvalFrame::make_expr_frame();
            auto base_val = eval(node->children[0].get(), scope, base_frame);

            EvalFrame rhs_frame = EvalFrame::make_expr_frame();
            auto rhs_val = eval(node->children[1].get(), scope, rhs_frame);

            std::string mem_name = node->val;
            auto *obj_ptr = base_val.as_object();
            if (obj_ptr != nullptr)
            {
                obj_ptr->value->members[mem_name] = std::move(rhs_val);
#ifdef SAND_ENABLE_QT_WIDGETS
                std::vector<std::string> dependencies;
                collectVariableDependencies(node->children[0].get(), dependencies);
                for (const auto &dependency : dependencies)
                    scope->notifyVariable(dependency);
#endif
                return RuntimeVal();
            }
            Console::setColor(Console::Color::Red);
            std::cerr << "[" << ln << "] Runtime error: member assign requires object instance\n";
            Console::setColor(Console::Color::Reset);
            return RuntimeVal();
        }
        case ASTNode::COMPOUND_ASSIGN:
        {
            std::string full = node->val;
            size_t colon = full.find(':');
            std::string op = full.substr(colon + 1);
            if (full.substr(0, 5) == "INDEX")
            {
                auto &idxNode = node->children[0];
                auto &rhsNode = node->children[1];
                auto &baseNode = node->children[2];

                EvalFrame b_frame = EvalFrame::make_expr_frame();
                RuntimeVal base = eval(baseNode.get(), scope, b_frame);

                EvalFrame i_frame = EvalFrame::make_expr_frame();
                RuntimeVal idxVal = eval(idxNode.get(), scope, i_frame);

                EvalFrame r_frame = EvalFrame::make_expr_frame();
                RuntimeVal rhsVal = eval(rhsNode.get(), scope, r_frame);

                auto *arr = base.as_array();
                auto *idxnum = idxVal.as_num();
                auto *rnum = rhsVal.as_num();
                if (arr && idxnum && rnum)
                {
                    size_t i;
                    if (!safe_to_size_t(idxnum->value, i) || i >= arr->value.size())
                    {
                        Console::setColor(Console::Color::Red);
                        std::cerr << "[" << ln << "] Runtime error: index invalid\n";
                        Console::setColor(Console::Color::Reset);
                        return RuntimeVal();
                    }
                    auto &lval = arr->value[i];
                    auto *lnum = lval.as_num();
                    if (!lnum)
                    {
                        Console::setColor(Console::Color::Red);
                        std::cerr << "[" << ln << "] Runtime error: compound assign requires number\n";
                        Console::setColor(Console::Color::Reset);
                        return RuntimeVal();
                    }
                    BigDecimal res;
                    if (op == "+=")
                        res = lnum->value + rnum->value;
                    else if (op == "-=")
                        res = lnum->value - rnum->value;
                    else if (op == "*=")
                        res = lnum->value * rnum->value;
                    else if (op == "/=")
                        res = lnum->value / rnum->value;
                    lval = std::move(RuntimeVal(res));
#ifdef SAND_ENABLE_QT_WIDGETS
                    std::vector<std::string> dependencies;
                    collectVariableDependencies(baseNode.get(), dependencies);
                    for (const auto &dependency : dependencies)
                        scope->notifyVariable(dependency);
#else
                    if (baseNode->kind == ASTNode::VAR)
                        scope->notifyVariable(baseNode->val);
#endif
                    return RuntimeVal();
                }
                return RuntimeVal();
            }
            else
            {
                std::string varname = full.substr(0, colon);
                auto pv = scope->get(varname);
                if (!pv)
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] undefined var " << varname << "\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }

                EvalFrame rhs_frame = EvalFrame::make_expr_frame();
                RuntimeVal rhs = eval(node->children[0].get(), scope, rhs_frame);

                auto *pv_num = pv->as_num();
                auto *rhs_num = rhs.as_num();
                if (!pv_num || !rhs_num)
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: compound assign requires number\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                BigDecimal res;
                if (op == "+=")
                    res = pv_num->value + rhs_num->value;
                else if (op == "-=")
                    res = pv_num->value - rhs_num->value;
                else if (op == "*=")
                    res = pv_num->value * rhs_num->value;
                else if (op == "/=")
                    res = pv_num->value / rhs_num->value;
                *pv = std::move(RuntimeVal(res));
                scope->notifyVariable(varname);
                return RuntimeVal();
            }
        }
        case ASTNode::INCDEC:
        {
            std::string v = node->val;
            if (v.substr(0, 5) == "INDEX")
            {
                std::string op = v.substr(6);
                auto &idxNode = node->children[0];
                auto &baseNode = node->children[1];

                EvalFrame b_frame = EvalFrame::make_expr_frame();
                RuntimeVal base = eval(baseNode.get(), scope, b_frame);

                EvalFrame i_frame = EvalFrame::make_expr_frame();
                RuntimeVal idxVal = eval(idxNode.get(), scope, i_frame);

                auto *arr = base.as_array();
                auto *idxnum = idxVal.as_num();
                if (!arr || !idxnum)
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: index invalid for ++/--\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                size_t i;
                if (!safe_to_size_t(idxnum->value, i) || i >= arr->value.size())
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: index invalid for ++/--\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                RuntimeVal &lv = arr->value[i];
                auto *lv_num = lv.as_num();
                if (!lv_num)
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: ++/-- only for number\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                if (op == "++")
                    lv_num->value = lv_num->value + BigDecimal("1");
                else
                    lv_num->value = lv_num->value - BigDecimal("1");
#ifdef SAND_ENABLE_QT_WIDGETS
                std::vector<std::string> dependencies;
                collectVariableDependencies(baseNode.get(), dependencies);
                for (const auto &dependency : dependencies)
                    scope->notifyVariable(dependency);
#else
                if (baseNode->kind == ASTNode::VAR)
                    scope->notifyVariable(baseNode->val);
#endif
                return RuntimeVal(lv_num->value);
            }
            else
            {
                bool is_inc = (v.find("++") != std::string::npos);
                std::string varname = v.substr(0, v.size() - 2);
                auto pv = scope->get(varname);
                auto *pv_num = pv ? pv->as_num() : nullptr;
                if (!pv || !pv_num)
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: ++/-- only for number variable\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                if (is_inc)
                    pv_num->value = pv_num->value + BigDecimal("1");
                else
                    pv_num->value = pv_num->value - BigDecimal("1");
                scope->notifyVariable(varname);
                return RuntimeVal(pv_num->value);
            }
        }
        case ASTNode::SLOT_CONNECT_EXPR:
        {
#ifdef SAND_ENABLE_QT_WIDGETS
            if (node->val.compare(0, 3, "qt:") == 0)
            {
                if (widgetStack.empty())
                    throw std::runtime_error("Qt slot connections must be declared inside a widget");
                EvalFrame slot_frame = EvalFrame::make_expr_frame();
                RuntimeVal slot_value = eval(node->children[1].get(), scope, slot_frame);
                const auto *function = slot_value.as_func();
                if (!function || !function->value.second)
                    throw std::runtime_error("Qt slot target must be a function or lambda with an implementation");

                const FuncT slot = function->value;
                std::vector<std::string> parameterTypes;
                size_t requiredParameterCount = 0;
                for (const auto &parameter : slot.first)
                {
                    if (parameter.name.rfind("...", 0) == 0)
                        break;
                    parameterTypes.push_back(parameter.type);
                    if (!parameter.default_expr)
                        ++requiredParameterCount;
                }
                QWidget *sender = widgetStack.back();
                QPointer<QWidget> senderGuard(sender);
                Scope *capturedScope = scope;
                const std::weak_ptr<void> scopeLifetime = scope->lifetime;
                qtWidgetRuntime.connectSignal(
                    sender,
                    node->val.substr(3),
                    parameterTypes,
                    requiredParameterCount,
                    [this, slot, senderGuard, capturedScope, scopeLifetime](
                        const std::vector<RuntimeVal> &arguments)
                    {
                        if (!senderGuard || scopeLifetime.expired())
                            return;
                        Scope callbackScope(capturedScope);
                        widgetStack.push_back(senderGuard);
                        try
                        {
                            std::vector<RuntimeVal> forwardedArguments = arguments;
                            const bool variadic = !slot.first.empty() &&
                                                  slot.first.back().name.rfind("...", 0) == 0;
                            if (!variadic && forwardedArguments.size() > slot.first.size())
                                forwardedArguments.resize(slot.first.size());
                            invokeFunction(slot, &callbackScope, forwardedArguments);
                        }
                        catch (const std::exception &error)
                        {
                            std::cerr << "Qt slot callback failed: " << error.what() << '\n';
                        }
                        catch (...)
                        {
                            std::cerr << "Qt slot callback failed with an unknown exception\n";
                        }
                        widgetStack.pop_back();
                    });
                return RuntimeVal();
            }
#endif
            ASTNode *signalExpression = node->children[0].get();
            std::string signalName;
            ASTNode *signalObjectExpression = signalExpression;
            if (signalExpression->kind == ASTNode::MEMBER_ACCESS)
            {
                signalName = signalExpression->val;
                signalObjectExpression = signalExpression->children[0].get();
            }
            EvalFrame lhs_frame = EvalFrame::make_expr_frame();
            auto lhsVal = eval(signalObjectExpression, scope, lhs_frame);
            auto *lhsObj = lhsVal.as_object();
            if (!lhsObj)
            {
                Console::setColor(Console::Color::Red);
                std::cerr << "[" << ln << "] Runtime error: connect(>>) left‑hand side must be object\n";
                Console::setColor(Console::Color::Reset);
                return RuntimeVal();
            }
            EvalFrame slot_frame = EvalFrame::make_expr_frame();
            auto slotVal = eval(node->children[1].get(), scope, slot_frame);
            auto *fptr = slotVal.as_func();
            if (!fptr)
            {
                Console::setColor(Console::Color::Red);
                std::cerr << "[" << ln << "] Runtime error: connect(>>) right‑hand side must be function(slot)\n";
                Console::setColor(Console::Color::Reset);
                return RuntimeVal();
            }
            if (signalName.empty())
                lhsObj->value->signalSlots.connections.push_back(fptr->value);
            else
                lhsObj->value->signalSlots.namedConnections[signalName].push_back(fptr->value);
            return RuntimeVal();
        }
        case ASTNode::SLOT_DISCONNECT_EXPR:
        {
            ASTNode *signalExpression = node->children[0].get();
            std::string signalName;
            ASTNode *signalObjectExpression = signalExpression;
            if (signalExpression->kind == ASTNode::MEMBER_ACCESS)
            {
                signalName = signalExpression->val;
                signalObjectExpression = signalExpression->children[0].get();
            }
            EvalFrame lhs_frame = EvalFrame::make_expr_frame();
            auto lhsVal = eval(signalObjectExpression, scope, lhs_frame);
            auto *lhsObj = lhsVal.as_object();
            if (!lhsObj)
            {
                Console::setColor(Console::Color::Red);
                std::cerr << "[" << ln << "] Runtime error: disconnect(!>) left‑hand side must be object\n";
                Console::setColor(Console::Color::Reset);
                return RuntimeVal();
            }
            auto &conn = signalName.empty()
                             ? lhsObj->value->signalSlots.connections
                             : lhsObj->value->signalSlots.namedConnections[signalName];
            if (node->val == "all")
            {
                conn.clear();
            }
            else
            {
                EvalFrame slot_frame = EvalFrame::make_expr_frame();
                auto slotVal = eval(node->children[1].get(), scope, slot_frame);
                auto *fptr = slotVal.as_func();
                if (!fptr)
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: disconnect(!>) argument must be function\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                ASTNode *targetBody = fptr->value.second;
                conn.erase(std::remove_if(conn.begin(), conn.end(),
                                          [&](const FuncT &ft)
                                          {
                                              return ft.second == targetBody;
                                          }),
                           conn.end());
            }
            return RuntimeVal();
        }
        case ASTNode::EMIT_EXPR:
        {
            ASTNode *signalExpression = node->children[0].get();
            ASTNode *signalObjectExpression = signalExpression;
            std::string signalName;
            std::vector<RuntimeVal> arguments;
            if (signalExpression->kind == ASTNode::CALL)
            {
                signalObjectExpression = nullptr;
                RuntimeVal *candidate = scope->get(signalExpression->val);
                if (candidate && candidate->as_object())
                    signalObjectExpression = nullptr;
                else
                    signalObjectExpression = signalExpression;
                if (!signalObjectExpression)
                {
                    EvalFrame argumentFrame = EvalFrame::make_expr_frame();
                    arguments.reserve(signalExpression->children.size());
                    for (const auto &argument : signalExpression->children)
                        arguments.push_back(eval(argument.get(), scope, argumentFrame));
                }
            }
            else if (signalExpression->kind == ASTNode::MEMBER_CALL)
            {
                signalName = signalExpression->val;
                signalObjectExpression = signalExpression->children[0].get();
                EvalFrame argumentFrame = EvalFrame::make_expr_frame();
                arguments.reserve(signalExpression->children.size() - 1);
                for (size_t i = 1; i < signalExpression->children.size(); ++i)
                    arguments.push_back(eval(signalExpression->children[i].get(), scope, argumentFrame));
            }
            EvalFrame obj_frame = EvalFrame::make_expr_frame();
            RuntimeVal signalObjVal;
            if (signalExpression->kind == ASTNode::CALL && !signalObjectExpression)
            {
                RuntimeVal *candidate = scope->get(signalExpression->val);
                signalObjVal = candidate->clone();
            }
            else
                signalObjVal = eval(signalObjectExpression, scope, obj_frame);
            auto *signalObj = signalObjVal.as_object();
            if (!signalObj)
            {
                Console::setColor(Console::Color::Red);
                std::cerr << "[" << ln << "] Runtime error: emit requires object instance\n";
                Console::setColor(Console::Color::Reset);
                return RuntimeVal();
            }
            const auto &connected = signalName.empty()
                                        ? signalObj->value->signalSlots.connections
                                        : signalObj->value->signalSlots.namedConnections[signalName];
            auto snapshot = connected;
            for (auto &ft : snapshot)
            {
                invokeFunction(ft, scope, arguments);
            }
            return RuntimeVal();
        }
        case ASTNode::UNARY:
        {
            EvalFrame sub_frame = EvalFrame::make_expr_frame();
            auto sub = eval(node->children[0].get(), scope, sub_frame);
            if (node->val == "!" || node->val == "not")
            {
                auto *subnum = sub.as_num();
                if (!subnum)
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: not expects number\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                return RuntimeVal((subnum->value == BigDecimal("0")) ? BigDecimal("1") : BigDecimal("0"));
            }
            else if (node->val == "-")
            {
                auto *subnum = sub.as_num();
                if (!subnum)
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: unary minus expects number\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                BigDecimal n = subnum->value;
                n.negative = !n.negative;
                return RuntimeVal(n);
            }
            return RuntimeVal();
        }
        case ASTNode::BINARY:
        {
            if (node->val == "&&" || node->val == "and")
            {
                EvalFrame lhs_frame = EvalFrame::make_expr_frame();
                auto lhs = eval(node->children[0].get(), scope, lhs_frame);
                auto *lnum = lhs.as_num();
                if (!lnum)
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: and requires number\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                if (lnum->value == BigDecimal("0"))
                    return RuntimeVal(BigDecimal("0"));

                EvalFrame rhs_frame = EvalFrame::make_expr_frame();
                auto rhs = eval(node->children[1].get(), scope, rhs_frame);
                auto *rnum = rhs.as_num();
                if (!rnum)
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: and requires number\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                return RuntimeVal((rnum->value == BigDecimal("0")) ? BigDecimal("0") : BigDecimal("1"));
            }
            if (node->val == "||" || node->val == "or")
            {
                EvalFrame lhs_frame = EvalFrame::make_expr_frame();
                auto lhs = eval(node->children[0].get(), scope, lhs_frame);
                auto *lnum = lhs.as_num();
                if (!lnum)
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: or requires number\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                if (!(lnum->value == BigDecimal("0")))
                    return RuntimeVal(BigDecimal("1"));

                EvalFrame rhs_frame = EvalFrame::make_expr_frame();
                auto rhs = eval(node->children[1].get(), scope, rhs_frame);
                auto *rnum = rhs.as_num();
                if (!rnum)
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: or requires number\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                return RuntimeVal((rnum->value == BigDecimal("0")) ? BigDecimal("0") : BigDecimal("1"));
            }

            EvalFrame lhs_frame = EvalFrame::make_expr_frame();
            auto lhs = eval(node->children[0].get(), scope, lhs_frame);

            EvalFrame rhs_frame = EvalFrame::make_expr_frame();
            auto rhs = eval(node->children[1].get(), scope, rhs_frame);

            auto *lnum = lhs.as_num();
            auto *rnum = rhs.as_num();
            if (node->val == "->")
            {
                auto *string = lhs.as_str();
                auto *pattern = rhs.as_str();
                if (!string || !pattern)
                    throw std::runtime_error("regex matching requires a string and regex literal");
                try
                {
                    return RuntimeVal(BigDecimal(std::regex_search(string->value, std::regex(pattern->value)) ? 1 : 0));
                }
                catch (const std::regex_error &error)
                {
                    throw std::runtime_error("invalid regex: " + std::string(error.what()));
                }
            }
            if (lnum && rnum)
            {
                auto &lv = lnum->value;
                auto &rv = rnum->value;
                if (node->val == "+")
                    return RuntimeVal(lv + rv);
                if (node->val == "-")
                    return RuntimeVal(lv - rv);
                if (node->val == "*")
                    return RuntimeVal(lv * rv);
                if (node->val == "/")
                    return RuntimeVal(lv / rv);
                if (node->val == "^")
                    return RuntimeVal(lv.pow(rv));
                if (node->val == "==")
                    return RuntimeVal(lv == rv ? BigDecimal(1) : BigDecimal(0));
                if (node->val == "!=")
                    return RuntimeVal(lv != rv ? BigDecimal(1) : BigDecimal(0));
                if (node->val == "<")
                    return RuntimeVal(lv < rv ? BigDecimal(1) : BigDecimal(0));
                if (node->val == ">")
                    return RuntimeVal(lv > rv ? BigDecimal(1) : BigDecimal(0));
                if (node->val == "<=")
                    return RuntimeVal(lv <= rv ? BigDecimal(1) : BigDecimal(0));
                if (node->val == ">=")
                    return RuntimeVal(lv >= rv ? BigDecimal(1) : BigDecimal(0));
            }
            if (node->val == "==" || node->val == "!=")
            {
                const auto *leftString = lhs.as_str();
                const auto *rightString = rhs.as_str();
                if (leftString && rightString)
                {
                    const bool equal = leftString->value == rightString->value;
                    return RuntimeVal(BigDecimal((node->val == "==" ? equal : !equal) ? 1 : 0));
                }
            }
            if (node->val == "+")
            {
                auto *lstr = lhs.as_str();
                auto *rstr = rhs.as_str();
                if (lstr && rstr)
                {
                    return RuntimeVal(lstr->value + rstr->value);
                }
            }
            Console::setColor(Console::Color::Red);
            std::cerr << "[" << ln << "] Runtime error: binary operand type mismatch\n";
            Console::setColor(Console::Color::Reset);
            return RuntimeVal();
        }
        case ASTNode::IF:
        {
            EvalFrame cond_frame = EvalFrame::make_expr_frame();
            auto cond = eval(node->children[0].get(), scope, cond_frame);
            auto *condnum = cond.as_num();
            if (!condnum)
            {
                Console::setColor(Console::Color::Red);
                std::cerr << "[" << ln << "] Runtime error: if‑condition must be number\n";
                Console::setColor(Console::Color::Reset);
                break;
            }
            if (!(condnum->value == BigDecimal("0")))
            {
                eval(node->children[1].get(), scope, frame);
            }
            else if (node->children.size() >= 3)
            {
                eval(node->children[2].get(), scope, frame);
            }
            return RuntimeVal();
        }
        case ASTNode::WHILE:
        {
            for (;;)
            {
                if (worker_cancelled(scope))
                    break;
                EvalFrame cond_frame = EvalFrame::make_expr_frame();
                auto cond = eval(node->children[0].get(), scope, cond_frame);
                auto *condnum = cond.as_num();
                if (!condnum)
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: while‑condition must be number\n";
                    Console::setColor(Console::Color::Reset);
                    break;
                }
                if (condnum->value == BigDecimal("0"))
                    break;

                eval(node->children[1].get(), scope, frame);

                if (frame.break_flag)
                {
                    frame.break_flag = false;
                    break;
                }
                if (frame.continue_flag)
                {
                    frame.continue_flag = false;
                    continue;
                }
                if (frame.has_return)
                {
                    return RuntimeVal();
                    break;
                }
            }
            return RuntimeVal();
        }
        case ASTNode::FOR_IN:
        {
            EvalFrame seq_frame = EvalFrame::make_expr_frame();
            auto seq_val = eval(node->children[0].get(), scope, seq_frame);
            auto *arrptr = seq_val.as_array();
            auto *range = seq_val.as_range();
            if (!arrptr && !range)
            {
                Console::setColor(Console::Color::Red);
                std::cerr << "[" << ln << "] Runtime error: foreach expects array or range\n";
                Console::setColor(Console::Color::Reset);
                return RuntimeVal();
            }
            auto run_item = [&](RuntimeVal &item, RuntimeVal *writeback)
            {
                Scope blk_scope(scope);
                blk_scope.set(node->val, item.clone());
                eval(node->children[1].get(), &blk_scope, frame);
                auto *modified = blk_scope.get(node->val);
                if (writeback && modified != nullptr)
                    *writeback = std::move(*modified);
                if (frame.break_flag)
                {
                    frame.break_flag = false;
                    return true;
                }
                if (frame.continue_flag)
                {
                    frame.continue_flag = false;
                    return false;
                }
                return frame.has_return;
            };
            if (arrptr)
            {
                Array &arr = arrptr->value;
                for (size_t idx = 0; idx < arr.size(); ++idx)
                {
                    if (worker_cancelled(scope))
                        break;
                    if (run_item(arr[idx], &arr[idx]))
                        break;
                }
            }
            else
            {
                BigDecimal current = range->start;
                while (range->contains(current))
                {
                    if (worker_cancelled(scope))
                        break;
                    RuntimeVal item(current);
                    if (run_item(item, nullptr))
                        break;
                    current = current + range->step;
                }
            }
            return RuntimeVal();
        }
        case ASTNode::SWITCH:
        {
            EvalFrame subject_frame = EvalFrame::make_expr_frame();
            RuntimeVal subject = eval(node->children[0].get(), scope, subject_frame);
            auto pattern_match = [&](auto &&self, ASTNode *pat, RuntimeVal &subj, Scope *sc, EvalFrame &ef) -> bool
            {
                if (pat->kind == ASTNode::BINARY)
                {
                    if (pat->val == "&&" || pat->val == "and")
                    {
                        auto lhsOk = self(self, pat->children[0].get(), subj, sc, ef);
                        auto rhsOk = self(self, pat->children[1].get(), subj, sc, ef);
                        return lhsOk && rhsOk;
                    }
                    if (pat->val == "||" || pat->val == "or")
                    {
                        auto lhsOk = self(self, pat->children[0].get(), subj, sc, ef);
                        if (lhsOk)
                            return true;
                        auto rhsOk = self(self, pat->children[1].get(), subj, sc, ef);
                        return rhsOk;
                    }
                }
                EvalFrame tmp = EvalFrame::make_expr_frame();
                RuntimeVal pv = eval(pat, sc, tmp);
                return (subj == pv);
            };

            bool branchFound = false;
            for (size_t ci = 1; ci < node->children.size(); ci++)
            {
                ASTNode *caseNode = node->children[ci].get();
                if (caseNode->kind != ASTNode::CASE_PATTERN)
                    continue;

                bool isDefault = (caseNode->val == "default" || caseNode->val == "zhumipingan");
                ASTNode *patternAst = caseNode->children[0].get();
                ASTNode *guardAst = caseNode->children[1].get();
                ASTNode *bodyAst = caseNode->children[2].get();

                bool match_ok = false;
                if (isDefault)
                {
                    match_ok = true;
                }
                else
                {
                    EvalFrame pef = EvalFrame::make_expr_frame();
                    match_ok = pattern_match(pattern_match, patternAst, subject, scope, pef);
                }
                if (!match_ok)
                    continue;
                EvalFrame guard_frame = EvalFrame::make_expr_frame();
                RuntimeVal guard_val = eval(guardAst, scope, guard_frame);
                auto *gnum = guard_val.as_num();
                if (!gnum || gnum->value == BigDecimal("0"))
                {
                    continue;
                }
                eval(bodyAst, scope, frame);
                branchFound = true;
                break;
            }
            (void)branchFound;
            return RuntimeVal();
        }
        case ASTNode::CASE_PATTERN:
        {
            return RuntimeVal();
        }
        case ASTNode::RANGE:
        {
            std::vector<BigDecimal> values;
            values.reserve(node->children.size());
            for (const auto &child : node->children)
            {
                EvalFrame arg_frame = EvalFrame::make_expr_frame();
                RuntimeVal arg = eval(child.get(), scope, arg_frame);
                const auto *number = arg.as_num();
                if (!number)
                    throw std::runtime_error("range endpoints and step must be numbers");
                values.push_back(number->value);
            }
            BigDecimal step("1");
            if (values.size() >= 3)
                step = values[2];
            return RuntimeVal(values[0], values[1], std::move(step));
        }
        case ASTNode::ARRAY_LIT:
        {
            Array arr;
            for (auto &c : node->children)
            {
                EvalFrame elem_frame = EvalFrame::make_expr_frame();
                arr.push_back(eval(c.get(), scope, elem_frame));
            }
            return RuntimeVal(std::move(arr));
        }
        case ASTNode::DICT_LIT:
        {
            Dict d;
            for (size_t i = 0; i < node->children.size(); i += 2)
            {
                EvalFrame k_frame = EvalFrame::make_expr_frame();
                auto k = eval(node->children[i].get(), scope, k_frame);

                EvalFrame v_frame = EvalFrame::make_expr_frame();
                auto v = eval(node->children[i + 1].get(), scope, v_frame);

                auto *k_arr = k.as_array();
                auto *k_dict = k.as_dict();
                if (k_arr || k_dict)
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: cannot use array/dict as dict key\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                d.insert_or_assign(std::move(k), std::move(v));
            }
            return RuntimeVal(std::move(d));
        }
        case ASTNode::LAMBDA_EXPR:
        {
            std::vector<FuncParamInfo> paramsInfo;
            size_t paramCnt = node->children.size() - 1;
            for (size_t i = 0; i < paramCnt; i++)
            {
                ASTNode *pd = node->children[i].get();
                FuncParamInfo pi;
                pi.name = pd->children[0]->val;
                pi.type = pd->val2;
                if (pd->children.size() >= 2)
                {
                    pi.default_expr = pd->children[1].get();
                }
                paramsInfo.push_back(std::move(pi));
            }
            ASTNode *bodyAst = node->children.back().get();
            FuncT ft = std::make_pair(std::move(paramsInfo), bodyAst);
            return RuntimeVal(std::move(ft));
        }
        case ASTNode::INDEX:
        {
            auto base_p = scope->get(node->val);
            auto base = base_p->clone();

            EvalFrame idx_frame = EvalFrame::make_expr_frame();
            auto idxv = eval(node->children[0].get(), scope, idx_frame);

            auto *arrptr = base.as_array();
            if (arrptr)
            {
                auto *idxnum = idxv.as_num();
                if (!idxnum)
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: array index must be number\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                size_t idx;
                if (!safe_to_size_t(idxnum->value, idx))
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: invalid index value\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                if (idx >= arrptr->value.size())
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: array index out of bounds\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                return arrptr->value[idx].clone();
            }
            if (auto *range = base.as_range())
            {
                auto *idxnum = idxv.as_num();
                if (!idxnum || idxnum->value.negative || !idxnum->value.fractional.empty() ||
                    idxnum->value >= range->size())
                    throw std::runtime_error("range index out of bounds");
                return RuntimeVal(range->start + range->step * idxnum->value);
            }
            auto *dictptr = base.as_dict();
            if (dictptr)
            {
                auto it = map_find_const(dictptr->value, idxv);
                if (it == dictptr->value.end())
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: dict key not found\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                return it->second.clone();
            }
            Console::setColor(Console::Color::Red);
            std::cerr << "[" << ln << "] Runtime error: index requires array/dict\n";
            Console::setColor(Console::Color::Reset);
            return RuntimeVal();
        }
        case ASTNode::MEMBER_ACCESS:
        {
#ifdef SAND_ENABLE_QT_WIDGETS
            if (!node->children.empty() && node->children[0]->kind == ASTNode::VAR)
            {
                if (QWidget *widget = resolveWidgetIdentifier(node->children[0]->val))
                {
                    return qtWidgetRuntime.propertyValue(widget, node->val);
                }
                if (node->children[0]->val == "self" ||
                    widgetIdentifiers.find(node->children[0]->val) != widgetIdentifiers.end())
                {
                    throw std::runtime_error("widget identifier '" + node->children[0]->val + "' refers to no live widget");
                }
            }
#endif
            EvalFrame base_frame = EvalFrame::make_expr_frame();
            auto base_val = eval(node->children[0].get(), scope, base_frame);
            std::string mem = node->val;
            auto *obj_ptr = base_val.as_object();
            if (obj_ptr != nullptr)
            {
                auto &members = obj_ptr->value->members;
                auto it = members.find(mem);
                if (it != members.end())
                {
                    return it->second.clone();
                }
                Console::setColor(Console::Color::Red);
                std::cerr << "[" << ln << "] Runtime error: object member '" << mem << "' not found\n";
                Console::setColor(Console::Color::Reset);
                return RuntimeVal();
            }
            auto *cls_ptr = base_val.as_classmeta();
            if (cls_ptr != nullptr)
            {
                ClassMeta *cm = cls_ptr->value.get();
                auto it = cm->static_methods.find(mem);
                if (it != cm->static_methods.end())
                {
                    return RuntimeVal(it->second);
                }
                Console::setColor(Console::Color::Red);
                std::cerr << "[" << ln << "] Runtime error: class static member " << mem << " not found\n";
                Console::setColor(Console::Color::Reset);
                return RuntimeVal();
            }
            Console::setColor(Console::Color::Red);
            std::cerr << "[" << ln << "] Runtime error: . operator needs object/class\n";
            Console::setColor(Console::Color::Reset);
            return RuntimeVal();
        }
        case ASTNode::MEMBER_CALL:
        {
            std::string method_name = node->val;
#ifdef SAND_ENABLE_QT_WIDGETS
            if (!node->children.empty() && node->children[0]->kind == ASTNode::VAR)
            {
                const std::string &receiverName = node->children[0]->val;
                if (QWidget *widget = resolveWidgetIdentifier(receiverName))
                {
                    std::vector<RuntimeVal> arguments;
                    arguments.reserve(node->children.size() - 1);
                    for (size_t i = 1; i < node->children.size(); ++i)
                    {
                        EvalFrame argumentFrame = EvalFrame::make_expr_frame();
                        arguments.push_back(eval(node->children[i].get(), scope, argumentFrame));
                    }
                    return qtWidgetRuntime.invokeMethod(widget, method_name, arguments);
                }
                if (receiverName == "self" ||
                    widgetIdentifiers.find(receiverName) != widgetIdentifiers.end())
                    throw std::runtime_error("widget identifier '" + receiverName + "' refers to no live widget");
            }
#endif
            bool is_super_call = false;
            std::shared_ptr<ClassMeta> super_lookup_meta;
            RuntimeVal base_val;
            RuntimeVal *mutableBase = nullptr;
            if (node->children[0]->kind == ASTNode::VAR && node->children[0]->val == "super")
            {
                is_super_call = true;
                auto p_super_meta = scope->get("__super_meta");
                auto p_self = scope->get("self");
                if (!p_super_meta || p_super_meta->as_classmeta() == nullptr || !p_self)
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: super can only be used inside instance method\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                super_lookup_meta = p_super_meta->as_classmeta()->value;
                base_val = p_self->clone();
            }
            else
            {
                if (node->children[0]->kind == ASTNode::VAR)
                    mutableBase = scope->get(node->children[0]->val);
                if (mutableBase)
                    base_val = mutableBase->clone();
                else
                {
                    EvalFrame base_frame = EvalFrame::make_expr_frame();
                    base_val = eval(node->children[0].get(), scope, base_frame);
                }
            }

            std::vector<RuntimeVal> arguments;
            const bool standardReceiver = base_val.as_str() || base_val.as_array() ||
                                          base_val.as_dict() || base_val.as_num();
            if (standardReceiver)
            {
                arguments.reserve(node->children.size() - 1);
                for (size_t i = 1; i < node->children.size(); ++i)
                {
                    EvalFrame argumentFrame = EvalFrame::make_expr_frame();
                    arguments.push_back(eval(node->children[i].get(), scope, argumentFrame));
                }
            }
            const auto requireArity = [&](size_t minimum, size_t maximum)
            {
                if (arguments.size() < minimum || arguments.size() > maximum)
                    throw std::runtime_error("member method '" + method_name + "' received the wrong number of arguments");
            };
            const auto stringArgument = [&](size_t index) -> const std::string &
            {
                const auto *string = arguments[index].as_str();
                if (!string)
                    throw std::runtime_error("argument " + std::to_string(index + 1) +
                                             " to '" + method_name + "' must be a string");
                return string->value;
            };
            const auto indexArgument = [&](size_t index) -> size_t
            {
                const auto *number = arguments[index].as_num();
                size_t result = 0;
                if (!number || !safe_to_size_t(number->value, result) ||
                    !number->value.fractional.empty())
                    throw std::runtime_error("argument " + std::to_string(index + 1) +
                                             " to '" + method_name + "' must be a non-negative integer");
                return result;
            };
            const auto notifyReceiverMutation = [&]()
            {
                if (mutableBase && node->children[0]->kind == ASTNode::VAR)
                    scope->notifyVariable(node->children[0]->val);
            };

            if (auto *string = base_val.as_str())
            {
                const std::string &value = string->value;
                if (method_name == "length" || method_name == "len" || method_name == "size")
                {
                    requireArity(0, 0);
                    return RuntimeVal(BigDecimal(std::to_string(value.size())));
                }
                if (method_name == "upper" || method_name == "toUpperCase" ||
                    method_name == "lower" || method_name == "toLowerCase")
                {
                    requireArity(0, 0);
                    std::string result = value;
                    const bool upper = method_name == "upper" || method_name == "toUpperCase";
                    std::transform(result.begin(), result.end(), result.begin(),
                                   [upper](unsigned char character)
                                   {
                                       return static_cast<char>(upper ? std::toupper(character)
                                                                      : std::tolower(character));
                                   });
                    return RuntimeVal(std::move(result));
                }
                if (method_name == "trim")
                {
                    requireArity(0, 0);
                    const size_t start = value.find_first_not_of(" \t\r\n");
                    if (start == std::string::npos)
                        return RuntimeVal(std::string());
                    const size_t end = value.find_last_not_of(" \t\r\n");
                    return RuntimeVal(value.substr(start, end - start + 1));
                }
                if (method_name == "contains" || method_name == "startsWith" ||
                    method_name == "endsWith" || method_name == "indexOf")
                {
                    requireArity(1, 1);
                    const std::string &needle = stringArgument(0);
                    if (method_name == "contains")
                        return RuntimeVal(BigDecimal(value.find(needle) != std::string::npos ? 1 : 0));
                    if (method_name == "startsWith")
                        return RuntimeVal(BigDecimal(value.compare(0, needle.size(), needle) == 0 ? 1 : 0));
                    if (method_name == "endsWith")
                        return RuntimeVal(BigDecimal(value.size() >= needle.size() &&
                                                             value.compare(value.size() - needle.size(), needle.size(), needle) == 0
                                                         ? 1
                                                         : 0));
                    const size_t found = value.find(needle);
                    return RuntimeVal(BigDecimal(found == std::string::npos ? -1 : static_cast<long long>(found)));
                }
                if (method_name == "replace")
                {
                    requireArity(2, 2);
                    const std::string &search = stringArgument(0);
                    const std::string &replacement = stringArgument(1);
                    if (search.empty())
                        throw std::runtime_error("replace() search text cannot be empty");
                    std::string result = value;
                    size_t position = 0;
                    while ((position = result.find(search, position)) != std::string::npos)
                    {
                        result.replace(position, search.size(), replacement);
                        position += replacement.size();
                    }
                    return RuntimeVal(std::move(result));
                }
                if (method_name == "split")
                {
                    requireArity(1, 1);
                    const std::string &separator = stringArgument(0);
                    if (separator.empty())
                        throw std::runtime_error("split() separator cannot be empty");
                    Array result;
                    size_t start = 0;
                    size_t position;
                    while ((position = value.find(separator, start)) != std::string::npos)
                    {
                        result.emplace_back(value.substr(start, position - start));
                        start = position + separator.size();
                    }
                    result.emplace_back(value.substr(start));
                    return RuntimeVal(std::move(result));
                }
                if (method_name == "substring" || method_name == "slice")
                {
                    requireArity(1, 2);
                    const size_t start = indexArgument(0);
                    if (start > value.size())
                        throw std::runtime_error("substring start is out of bounds");
                    const size_t count = arguments.size() == 2 ? indexArgument(1) : std::string::npos;
                    return RuntimeVal(value.substr(start, count));
                }
                if (method_name == "toNumber" || method_name == "number")
                {
                    requireArity(0, 0);
                    try
                    {
                        return RuntimeVal(BigDecimal(value));
                    }
                    catch (const std::exception &)
                    {
                        throw std::runtime_error("string cannot be converted to a number");
                    }
                }
                throw std::runtime_error("unknown string member method '" + method_name + "'");
            }

            if (auto *array = base_val.as_array())
            {
                const bool mutates = method_name == "append" || method_name == "push" ||
                                     method_name == "pop" || method_name == "reverse" ||
                                     method_name == "clear";
                ArrayValue *target = mutableBase ? mutableBase->as_array() : nullptr;
                if (mutates && !target)
                    throw std::runtime_error("mutating array methods require a variable receiver");
                if (method_name == "length" || method_name == "len" || method_name == "size")
                {
                    requireArity(0, 0);
                    return RuntimeVal(BigDecimal(std::to_string(array->value.size())));
                }
                if (method_name == "append" || method_name == "push")
                {
                    requireArity(1, 1);
                    target->value.push_back(arguments[0].clone());
                    notifyReceiverMutation();
                    return RuntimeVal(BigDecimal(std::to_string(target->value.size())));
                }
                if (method_name == "pop")
                {
                    requireArity(0, 0);
                    if (target->value.empty())
                        throw std::runtime_error("cannot pop an empty array");
                    RuntimeVal result = target->value.back().clone();
                    target->value.pop_back();
                    notifyReceiverMutation();
                    return result;
                }
                if (method_name == "at")
                {
                    requireArity(1, 1);
                    const size_t index = indexArgument(0);
                    if (index >= array->value.size())
                        throw std::runtime_error("array index is out of bounds");
                    return array->value[index].clone();
                }
                if (method_name == "contains" || method_name == "indexOf")
                {
                    requireArity(1, 1);
                    const auto it = std::find(array->value.begin(), array->value.end(), arguments[0]);
                    if (method_name == "contains")
                        return RuntimeVal(BigDecimal(it == array->value.end() ? 0 : 1));
                    return RuntimeVal(BigDecimal(it == array->value.end()
                                                     ? -1
                                                     : std::distance(array->value.begin(), it)));
                }
                if (method_name == "join")
                {
                    requireArity(1, 1);
                    const std::string &separator = stringArgument(0);
                    std::string result;
                    for (size_t i = 0; i < array->value.size(); ++i)
                    {
                        if (i)
                            result += separator;
                        result += array->value[i].to_string();
                    }
                    return RuntimeVal(std::move(result));
                }
                if (method_name == "reverse")
                {
                    requireArity(0, 0);
                    std::reverse(target->value.begin(), target->value.end());
                    notifyReceiverMutation();
                    return mutableBase->clone();
                }
                if (method_name == "clear")
                {
                    requireArity(0, 0);
                    target->value.clear();
                    notifyReceiverMutation();
                    return RuntimeVal();
                }
                throw std::runtime_error("unknown array member method '" + method_name + "'");
            }

            if (auto *dict = base_val.as_dict())
            {
                const bool mutates = method_name == "set" || method_name == "remove" ||
                                     method_name == "clear";
                DictValue *target = mutableBase ? mutableBase->as_dict() : nullptr;
                if (mutates && !target)
                    throw std::runtime_error("mutating dictionary methods require a variable receiver");
                if (method_name == "length" || method_name == "len" || method_name == "size")
                {
                    requireArity(0, 0);
                    return RuntimeVal(BigDecimal(std::to_string(dict->value.size())));
                }
                if (method_name == "containsKey" || method_name == "has")
                {
                    requireArity(1, 1);
                    return RuntimeVal(BigDecimal(map_find_const(dict->value, arguments[0]) != dict->value.end() ? 1 : 0));
                }
                if (method_name == "get")
                {
                    requireArity(1, 1);
                    const auto it = map_find_const(dict->value, arguments[0]);
                    if (it == dict->value.end())
                        throw std::runtime_error("dictionary key not found");
                    return it->second.clone();
                }
                if (method_name == "set")
                {
                    requireArity(2, 2);
                    target->value[arguments[0].clone()] = arguments[1].clone();
                    notifyReceiverMutation();
                    return arguments[1].clone();
                }
                if (method_name == "remove")
                {
                    requireArity(1, 1);
                    const auto it = map_find_const(target->value, arguments[0]);
                    if (it == target->value.end())
                        return RuntimeVal(BigDecimal(0));
                    target->value.erase(it);
                    notifyReceiverMutation();
                    return RuntimeVal(BigDecimal(1));
                }
                if (method_name == "keys" || method_name == "values")
                {
                    requireArity(0, 0);
                    Array result;
                    for (const auto &item : dict->value)
                        result.push_back((method_name == "keys" ? item.first : item.second).clone());
                    return RuntimeVal(std::move(result));
                }
                if (method_name == "clear")
                {
                    requireArity(0, 0);
                    target->value.clear();
                    notifyReceiverMutation();
                    return RuntimeVal();
                }
                throw std::runtime_error("unknown dictionary member method '" + method_name + "'");
            }

            if (auto *number = base_val.as_num())
            {
                if (method_name == "abs")
                {
                    requireArity(0, 0);
                    BigDecimal result = number->value;
                    result.negative = false;
                    return RuntimeVal(std::move(result));
                }
                if (method_name == "sqrt" || method_name == "cbrt")
                {
                    requireArity(0, 0);
                    if (method_name == "sqrt" && number->value.negative)
                        throw std::runtime_error("sqrt() negative input");
                    return RuntimeVal(method_name == "sqrt" ? number->value.sqrt() : number->value.cbrt());
                }
                if (method_name == "pow")
                {
                    requireArity(1, 1);
                    const auto *exponent = arguments[0].as_num();
                    if (!exponent)
                        throw std::runtime_error("pow() exponent must be a number");
                    return RuntimeVal(number->value.pow(exponent->value));
                }
                if (method_name == "toString" || method_name == "string")
                {
                    requireArity(0, 0);
                    return RuntimeVal(number->value.to_string());
                }
                throw std::runtime_error("unknown number member method '" + method_name + "'");
            }

            auto *obj_ptr = base_val.as_object();
            if (obj_ptr != nullptr)
            {
                ObjectInstance &obj = *obj_ptr->value;
                ClassMeta *meta = obj.meta.get();
                FuncT *ft_ptr;
                if (is_super_call)
                {
                    ft_ptr = lookup_instance_method_from(super_lookup_meta.get(), method_name);
                }
                else
                {
                    ft_ptr = lookup_instance_method(meta, method_name);
                }
                if (!ft_ptr)
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: no instance method " << method_name << "\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                FuncT &ft = *ft_ptr;
                Scope fscope(scope);
                fscope.set("self", base_val.clone());
                fscope.set("__super_meta", RuntimeVal(obj.meta->super_meta));

                size_t argCount = node->children.size() - 1;
                std::vector<FuncParamInfo> &params = ft.first;
                ASTNode *func_body = ft.second;

                int variadicIndex = -1;
                for (int pi = 0; pi < (int)params.size(); pi++)
                {
                    if (params[pi].name.substr(0, 3) == "...")
                    {
                        variadicIndex = pi;
                        break;
                    }
                }
                Array restArr;
                for (size_t argIdx = 0; argIdx < argCount; argIdx++)
                {
                    EvalFrame arg_frame = EvalFrame::make_expr_frame();
                    auto argVal = eval(node->children[argIdx + 1].get(), scope, arg_frame);
                    int paramIdx = static_cast<int>(argIdx) + 1;
                    if (variadicIndex != -1 && paramIdx >= variadicIndex)
                    {
                        restArr.push_back(std::move(argVal));
                    }
                    else
                    {
                        fscope.set(params[paramIdx].name, std::move(argVal));
                    }
                }
                for (int pi = 1; pi < (int)params.size(); pi++)
                {
                    FuncParamInfo &pinfo = params[pi];
                    if (pinfo.name.substr(0, 3) == "...")
                    {
                        std::string realName = pinfo.name.substr(3);
                        fscope.set(realName, RuntimeVal(std::move(restArr)));
                        continue;
                    }
                    int userArgCnt = static_cast<int>(argCount);
                    if (pi < userArgCnt + 1 && (variadicIndex == -1 || pi < variadicIndex))
                    {
                        continue;
                    }
                    if (pinfo.default_expr != nullptr)
                    {
                        EvalFrame def_frame = EvalFrame::make_expr_frame();
                        RuntimeVal defVal = eval(pinfo.default_expr, &fscope, def_frame);
                        fscope.set(pinfo.name, std::move(defVal));
                    }
                    else
                    {
                        Console::setColor(Console::Color::Red);
                        std::cerr << "[" << ln << "] Runtime error: method missing argument '" << pinfo.name << "' no default\n";
                        Console::setColor(Console::Color::Reset);
                        return RuntimeVal();
                    }
                }

                EvalFrame child_frame = frame.make_child();
                eval(func_body, &fscope, child_frame);
                return RuntimeVal(std::move(child_frame.ret_val));
            }
            auto *cls_ptr = base_val.as_classmeta();
            if (cls_ptr != nullptr)
            {
                ClassMeta *cm = cls_ptr->value.get();
                FuncT *ft_ptr = lookup_static_method(cm, method_name);
                if (!ft_ptr)
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: no static method " << method_name << " on class\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                FuncT &ft = *ft_ptr;
                Scope fscope(scope);
                std::vector<FuncParamInfo> &params = ft.first;
                ASTNode *func_body = ft.second;

                size_t argCount = node->children.size() - 1;
                int variadicIndex = -1;
                for (int pi = 0; pi < (int)params.size(); pi++)
                {
                    if (params[pi].name.substr(0, 3) == "...")
                    {
                        variadicIndex = pi;
                        break;
                    }
                }
                Array restArr;
                for (size_t i = 0; i < argCount; i++)
                {
                    EvalFrame arg_frame = EvalFrame::make_expr_frame();
                    auto argVal = eval(node->children[i + 1].get(), scope, arg_frame);
                    if (variadicIndex != -1 && (int)i >= variadicIndex)
                    {
                        restArr.push_back(std::move(argVal));
                    }
                    else
                    {
                        fscope.set(params[i].name, std::move(argVal));
                    }
                }

                for (int pi = 0; pi < (int)params.size(); pi++)
                {
                    FuncParamInfo &pinfo = params[pi];
                    if (pinfo.name.substr(0, 3) == "...")
                    {
                        std::string realName = pinfo.name.substr(3);
                        fscope.set(realName, RuntimeVal(std::move(restArr)));
                        continue;
                    }
                    if ((size_t)pi < argCount && (variadicIndex == -1 || pi < (size_t)variadicIndex))
                    {
                        continue;
                    }
                    if (pinfo.default_expr != nullptr)
                    {
                        EvalFrame def_frame = EvalFrame::make_expr_frame();
                        RuntimeVal defVal = eval(pinfo.default_expr, &fscope, def_frame);
                        fscope.set(pinfo.name, std::move(defVal));
                    }
                    else
                    {
                        Console::setColor(Console::Color::Red);
                        std::cerr << "[" << ln << "] Runtime error: static method missing argument '" << pinfo.name << "' no default\n";
                        Console::setColor(Console::Color::Reset);
                        return RuntimeVal();
                    }
                }

                EvalFrame child_frame = frame.make_child();
                eval(func_body, &fscope, child_frame);
                return RuntimeVal(std::move(child_frame.ret_val));
            }
            Console::setColor(Console::Color::Red);
            std::cerr << "[" << ln << "] Runtime error: member call requires object/class\n";
            Console::setColor(Console::Color::Reset);
            return RuntimeVal();
        }
        case ASTNode::CLASS_DEF:
        {
            auto meta = std::make_shared<ClassMeta>();
            meta->name = node->val;
            meta->super_class_name = node->val2;
            meta->super_meta = resolve_superclass(meta->super_class_name, scope, node->line);
            for (auto &child : node->children)
            {
                if (child->kind != ASTNode::FUNC_DEF)
                    continue;
                std::string tag = child->val;
                auto sep = tag.find('|');
                std::string fname = tag.substr(0, sep);
                std::string mode = tag.substr(sep + 1);
                FuncT ft;
                std::vector<FuncParamInfo> paramsInfo;
                size_t paramCnt = child->children.size() - 1;
                for (size_t i = 0; i < paramCnt; ++i)
                {
                    ASTNode *pd = child->children[i].get();
                    FuncParamInfo pi;
                    pi.name = pd->children[0]->val;
                    pi.type = pd->val2;
                    if (pd->children.size() >= 2)
                    {
                        pi.default_expr = pd->children[1].get();
                    }
                    paramsInfo.push_back(std::move(pi));
                }
                ASTNode *body = child->children.back().get();
                ft = std::make_pair(std::move(paramsInfo), body);
                if (mode == "instance")
                {
                    meta->instance_methods[fname] = ft;
                }
                else if (mode == "static")
                {
                    meta->static_methods[fname] = ft;
                }
            }
            scope->set(node->val, RuntimeVal(std::move(meta)));
            return RuntimeVal();
        }
        case ASTNode::NEW_OBJ:
        {
            RuntimeVal *cls_val_ptr = scope->get(node->val);
            if (!cls_val_ptr)
            {
                Console::setColor(Console::Color::Red);
                std::cerr << "[" << ln << "] Runtime error: new requires class\n";
                Console::setColor(Console::Color::Reset);
                return RuntimeVal();
            }
            auto *cls_ptr = cls_val_ptr->as_classmeta();
            if (!cls_ptr)
            {
                Console::setColor(Console::Color::Red);
                std::cerr << "[" << ln << "] Runtime error: new requires class\n";
                Console::setColor(Console::Color::Reset);
                return RuntimeVal();
            }
            std::shared_ptr<ClassMeta> meta_raw = cls_ptr->value;
            std::shared_ptr<ObjectInstance> obj_inst_ptr = std::make_shared<ObjectInstance>(meta_raw, std::unordered_map<std::string, RuntimeVal>{});
            RuntimeVal obj_val(obj_inst_ptr);
            auto it_init = obj_inst_ptr->meta->instance_methods.find("init");
            if (it_init != obj_inst_ptr->meta->instance_methods.end())
            {
                FuncT &init_ft = it_init->second;
                Scope fscope(scope);
                fscope.set("self", obj_val.clone());
                fscope.set("__super_meta", RuntimeVal(obj_inst_ptr->meta->super_meta));

                std::vector<FuncParamInfo> &params = init_ft.first;
                ASTNode *func_body = init_ft.second;
                size_t argCount = node->children.size();

                int variadicIndex = -1;
                for (int pi = 0; pi < (int)params.size(); pi++)
                {
                    if (params[pi].name.substr(0, 3) == "...")
                    {
                        variadicIndex = pi;
                        break;
                    }
                }
                Array restArr;

                for (size_t argIdx = 0; argIdx < argCount; argIdx++)
                {
                    EvalFrame arg_frame = EvalFrame::make_expr_frame();
                    auto argVal = eval(node->children[argIdx].get(), scope, arg_frame);
                    int paramIdx = static_cast<int>(argIdx) + 1;
                    if (variadicIndex != -1 && paramIdx >= variadicIndex)
                    {
                        restArr.push_back(std::move(argVal));
                    }
                    else
                    {
                        fscope.set(params[paramIdx].name, std::move(argVal));
                    }
                }

                for (int pi = 1; pi < (int)params.size(); pi++)
                {
                    FuncParamInfo &pinfo = params[pi];
                    if (pinfo.name.substr(0, 3) == "...")
                    {
                        std::string realName = pinfo.name.substr(3);
                        fscope.set(realName, RuntimeVal(std::move(restArr)));
                        continue;
                    }
                    int userArgCnt = static_cast<int>(argCount);
                    if (pi < userArgCnt + 1 && (variadicIndex == -1 || pi < variadicIndex))
                    {
                        continue;
                    }
                    if (pinfo.default_expr != nullptr)
                    {
                        EvalFrame def_frame = EvalFrame::make_expr_frame();
                        RuntimeVal defVal = eval(pinfo.default_expr, &fscope, def_frame);
                        fscope.set(pinfo.name, std::move(defVal));
                    }
                    else
                    {

                        Console::setColor(Console::Color::Red);
                        std::cerr << "[" << ln << "] Runtime error: constructor init missing argument '" << pinfo.name << "' no default\n";
                        Console::setColor(Console::Color::Reset);
                        return RuntimeVal();
                    }
                }

                EvalFrame subframe = frame.make_child();
                eval(func_body, &fscope, subframe);
            }
            return obj_val;
        }
        case ASTNode::FUNC_DEF:
        {
            std::vector<FuncParamInfo> paramsInfo;
            size_t paramCnt = node->children.size() - 1;
            for (size_t i = 0; i < paramCnt; i++)
            {
                ASTNode *pd = node->children[i].get();
                FuncParamInfo pi;
                pi.name = pd->children[0]->val;
                pi.type = pd->val2;
                if (pd->children.size() >= 2)
                {
                    pi.default_expr = pd->children[1].get();
                }
                paramsInfo.push_back(std::move(pi));
            }
            ASTNode *body = node->children.back().get();
            scope->set(node->val, RuntimeVal(std::make_pair(std::move(paramsInfo), body), node->val2 == "worker"));
            return RuntimeVal();
        }
        case ASTNode::CALL:
        {
            size_t ln = node->line;
#ifdef SAND_ENABLE_QT_NETWORK
            if (node->val == "httpGet" || node->val == "httpPost")
            {
                const size_t expectedArgs = node->val == "httpGet" ? 1 : 2;
                if (node->children.size() != expectedArgs)
                    throw std::runtime_error(node->val + "() expects " +
                                             std::to_string(expectedArgs) + " argument(s)");

                EvalFrame urlFrame = EvalFrame::make_expr_frame();
                RuntimeVal urlValue = eval(node->children[0].get(), scope, urlFrame);
                const auto *url = urlValue.as_str();
                if (!url)
                    throw std::runtime_error(node->val + "() URL must be a string");

                std::string body;
                if (node->val == "httpPost")
                {
                    EvalFrame bodyFrame = EvalFrame::make_expr_frame();
                    RuntimeVal bodyValue = eval(node->children[1].get(), scope, bodyFrame);
                    const auto *bodyString = bodyValue.as_str();
                    if (!bodyString)
                        throw std::runtime_error("httpPost() body must be a string");
                    body = bodyString->value;
                }

                return RuntimeVal(qt_network_runtime::request(node->val == "httpGet" ? "GET" : "POST",
                                                              url->value, body));
            }
#endif
            if (node->val == "output")
            {
                for (auto &child : node->children)
                {
                    EvalFrame arg_frame = EvalFrame::make_expr_frame();
                    auto arg = eval(child.get(), scope, arg_frame);
                    if (arg.type() == RtKind::STRING)
                    {
                        Console::printColored(arg.as_str()->value,colorMode);
                    }
                    else
                    {
                        Console::printColored(arg.to_string(),colorMode);
                    }
                }
                std::cout.flush();
                return RuntimeVal();
            }
            if (node->val == "outputLine")
            {
                for (auto &child : node->children)
                {
                    EvalFrame arg_frame = EvalFrame::make_expr_frame();
                    auto arg = eval(child.get(), scope, arg_frame);
                    if (arg.type() == RtKind::STRING)
                    {
                        Console::printColored(arg.as_str()->value,colorMode);
                    }
                    else
                    {
                        Console::printColored(arg.to_string(),colorMode);
                    }
                }
                std::cout << "\n";
                std::cout.flush();
                return RuntimeVal();
            }
            if (node->val == "setOutputColor")
            {
                EvalFrame arg_frame = EvalFrame::make_expr_frame();
                auto arg = eval(node->children[0].get(), scope, arg_frame);
                auto *strptr = arg.as_str();
                if (!strptr)
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: system() argument must be string\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                if (strptr->value == "Red"){
                    colorMode = Console::Color::Red;
                }else if (strptr->value == "Yellow"){
                    colorMode = Console::Color::Yellow;
                }else if (strptr->value == "Green"){
                    colorMode = Console::Color::Green;
                }else if (strptr->value == "Cyan"){
                    colorMode = Console::Color::Cyan;
                }else if (strptr->value == "Magenta"){
                    colorMode = Console::Color::Magenta;
                }else if (strptr->value == "BrightGreen"){
                    colorMode = Console::Color::BrightGreen;
                }else if (strptr->value == "BrightRed"){
                    colorMode = Console::Color::BrightRed;
                }else if (strptr->value == "Reset"){
                    colorMode = Console::Color::Reset;
                }else if (strptr->value == "White"){
                    colorMode = Console::Color::White;
                }
                return RuntimeVal();
            }
            if (node->val == "prminput")
            {
                EvalFrame arg_frame = EvalFrame::make_expr_frame();
                auto arg = eval(node->children[0].get(), scope, arg_frame);
                if (arg.type() == RtKind::STRING)
                {
                    std::cout << arg.as_str()->value;
                }
                else
                {
                    std::cout << arg.to_string();
                }
                std::cout.flush();
                std::string s;
                std::getline(std::cin, s);
                if (std::cin.fail())
                {
                    std::cin.clear();
                    Console::setColor(Console::Color::Red);
                    std::cerr << "Input Error!\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal("");
                }
                return RuntimeVal(s);
            }
            if (node->val == "input")
            {
                std::string s;
                std::getline(std::cin, s);
                if (std::cin.fail())
                {
                    std::cin.clear();
                    Console::setColor(Console::Color::Red);
                    std::cerr << "Input Error!\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal("");
                }
                return RuntimeVal(s);
            }
            if (node->val == "number")
            {
                if (node->children.size() != 1)
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: tonum() expects exactly one argument\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                EvalFrame arg_frame = EvalFrame::make_expr_frame();
                auto arg = eval(node->children[0].get(), scope, arg_frame);
                auto *sptr = arg.as_str();
                if (!sptr)
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: tonum() argument must be string\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                BigDecimal tempNum;
                try
                {
                    tempNum = BigDecimal(sptr->value);
                }
                catch (...)
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: tonum() invalid number string: " << sptr->value << "\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                return RuntimeVal(std::move(tempNum));
            }
            if (node->val == "string")
            {
                if (node->children.size() != 1)
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: tostring() expects exactly one argument\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                EvalFrame arg_frame = EvalFrame::make_expr_frame();
                auto arg = eval(node->children[0].get(), scope, arg_frame);
                return RuntimeVal(arg.to_string());
            }
            if (node->val == "time")
            {
                if (node->children.size() != 0)
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: time() takes no arguments\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                auto now = std::chrono::system_clock::now();
                auto sec = std::chrono::duration_cast<std::chrono::seconds>(now.time_since_epoch()).count();
                return RuntimeVal(BigDecimal(std::to_string(sec)));
            }
            if (node->val == "time_ms")
            {
                if (node->children.size() != 0)
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: time_ms() takes no arguments\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                auto now = std::chrono::system_clock::now();
                auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();
                return RuntimeVal(BigDecimal(std::to_string(ms)));
            }
            if (node->val == "load_plugin" || node->val == "plugin_call" || node->val == "unload_plugin")
            {
                if (node->val == "load_plugin")
                {
                    if (node->children.size() != 1)
                        throw std::runtime_error("load_plugin() expects library path");
                    EvalFrame pathFrame = EvalFrame::make_expr_frame();
                    RuntimeVal pathValue = eval(node->children[0].get(), scope, pathFrame);
                    auto *path = pathValue.as_str();
                    if (!path)
                        throw std::runtime_error("load_plugin() path must be string");
#ifdef _WIN32
                    HMODULE handle = LoadLibraryA(path->value.c_str());
                    if (!handle)
                        throw std::runtime_error("cannot load plugin '" + path->value + "'");
#else
                    void *handle = dlopen(path->value.c_str(), RTLD_NOW | RTLD_LOCAL);
                    if (!handle)
                        throw std::runtime_error("cannot load plugin '" + path->value + "'");
#endif
                    int id = nextPluginId++;
                    pluginLibraries[id] = handle;
                    return RuntimeVal(BigDecimal(id));
                }
                if (node->val == "unload_plugin")
                {
                    if (node->children.size() != 1)
                        throw std::runtime_error("unload_plugin() expects plugin id");
                    EvalFrame idFrame = EvalFrame::make_expr_frame();
                    RuntimeVal idValue = eval(node->children[0].get(), scope, idFrame);
                    auto *idNumber = idValue.as_num();
                    if (!idNumber)
                        throw std::runtime_error("unload_plugin() plugin id must be number");
                    size_t id;
                    if (!safe_to_size_t(idNumber->value, id))
                        throw std::runtime_error("unload_plugin() invalid plugin id");
                    auto it = pluginLibraries.find(static_cast<int>(id));
                    if (it == pluginLibraries.end())
                        throw std::runtime_error("unload_plugin() unknown plugin id");
#ifdef _WIN32
                    FreeLibrary(it->second);
#else
                    dlclose(it->second);
#endif
                    pluginLibraries.erase(it);
                    return RuntimeVal();
                }
                if (node->children.size() != 3)
                    throw std::runtime_error(node->val + "() expects plugin id, name, and arguments");
                EvalFrame idFrame = EvalFrame::make_expr_frame();
                EvalFrame nameFrame = EvalFrame::make_expr_frame();
                EvalFrame argsFrame = EvalFrame::make_expr_frame();
                RuntimeVal idValue = eval(node->children[0].get(), scope, idFrame);
                RuntimeVal nameValue = eval(node->children[1].get(), scope, nameFrame);
                RuntimeVal argsValue = eval(node->children[2].get(), scope, argsFrame);
                auto *idNumber = idValue.as_num();
                auto *name = nameValue.as_str();
                auto *args = argsValue.as_str();
                if (!idNumber || !name || !args)
                    throw std::runtime_error(node->val + "() arguments have invalid types");
                size_t id;
                if (!safe_to_size_t(idNumber->value, id))
                    throw std::runtime_error(node->val + "() invalid plugin id");
                auto it = pluginLibraries.find(static_cast<int>(id));
                if (it == pluginLibraries.end())
                    throw std::runtime_error(node->val + "() unknown plugin id");
#ifdef _WIN32
                using CallFn = const char *(*)(const char *, const char *);
                auto call = reinterpret_cast<CallFn>(GetProcAddress(it->second, "sand_plugin_call"));
#else
                using CallFn = const char *(*)(const char *, const char *);
                auto call = reinterpret_cast<CallFn>(dlsym(it->second, "sand_plugin_call"));
#endif
                if (!call)
                    throw std::runtime_error("plugin does not export sand_plugin_call");
                const char *result = call(name->value.c_str(), args->value.c_str());
                return RuntimeVal(result ? std::string(result) : std::string());
            }
            if (node->val == "file_open" || node->val == "file_read" ||
                node->val == "file_write" || node->val == "file_close" ||
                node->val == "read_file" || node->val == "write_file")
            {
                if (node->val == "read_file")
                {
                    if (node->children.size() != 1)
                        throw std::runtime_error("read_file() expects path");
                    EvalFrame argFrame = EvalFrame::make_expr_frame();
                    RuntimeVal pathValue = eval(node->children[0].get(), scope, argFrame);
                    auto *path = pathValue.as_str();
                    if (!path)
                        throw std::runtime_error("read_file() path must be string");
                    std::ifstream input(path->value);
                    if (!input.is_open())
                        throw std::runtime_error("cannot open file '" + path->value + "'");
                    return RuntimeVal(std::string((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>()));
                }
                if (node->val == "write_file")
                {
                    if (node->children.size() != 2)
                        throw std::runtime_error("write_file() expects path and text");
                    EvalFrame pathFrame = EvalFrame::make_expr_frame();
                    EvalFrame textFrame = EvalFrame::make_expr_frame();
                    RuntimeVal pathValue = eval(node->children[0].get(), scope, pathFrame);
                    RuntimeVal textValue = eval(node->children[1].get(), scope, textFrame);
                    auto *path = pathValue.as_str();
                    auto *text = textValue.as_str();
                    if (!path || !text)
                        throw std::runtime_error("write_file() path and text must be strings");
                    std::ofstream output(path->value, std::ios::out | std::ios::trunc);
                    if (!output.is_open())
                        throw std::runtime_error("cannot open file '" + path->value + "'");
                    output << text->value;
                    return RuntimeVal(BigDecimal(output.good() ? "1" : "0"));
                }
                if (node->val == "file_open")
                {
                    if (node->children.size() != 2)
                        throw std::runtime_error("file_open() expects path and mode");
                    EvalFrame pathFrame = EvalFrame::make_expr_frame();
                    EvalFrame modeFrame = EvalFrame::make_expr_frame();
                    RuntimeVal pathValue = eval(node->children[0].get(), scope, pathFrame);
                    RuntimeVal modeValue = eval(node->children[1].get(), scope, modeFrame);
                    auto *path = pathValue.as_str();
                    auto *mode = modeValue.as_str();
                    if (!path || !mode)
                        throw std::runtime_error("file_open() path and mode must be strings");
                    std::ios::openmode flags = std::ios::binary;
                    if (mode->value == "r")
                        flags |= std::ios::in;
                    else if (mode->value == "w")
                        flags |= std::ios::out | std::ios::trunc;
                    else if (mode->value == "a")
                        flags |= std::ios::out | std::ios::app;
                    else
                        throw std::runtime_error("file_open() mode must be r, w, or a");
                    auto stream = std::make_shared<std::fstream>(path->value, flags);
                    if (!stream->is_open())
                        throw std::runtime_error("cannot open file '" + path->value + "'");
                    int id = nextFileStreamId++;
                    fileStreams[id] = stream;
                    return RuntimeVal(BigDecimal(id));
                }
                if (node->children.size() < 1)
                    throw std::runtime_error(node->val + "() expects stream id");
                EvalFrame idFrame = EvalFrame::make_expr_frame();
                RuntimeVal idValue = eval(node->children[0].get(), scope, idFrame);
                auto *idNumber = idValue.as_num();
                if (!idNumber)
                    throw std::runtime_error(node->val + "() stream id must be number");
                size_t id;
                if (!safe_to_size_t(idNumber->value, id))
                    throw std::runtime_error(node->val + "() invalid stream id");
                auto it = fileStreams.find(static_cast<int>(id));
                if (it == fileStreams.end())
                    throw std::runtime_error(node->val + "() unknown stream id");
                if (node->val == "file_close")
                {
                    it->second->close();
                    fileStreams.erase(it);
                    return RuntimeVal();
                }
                if (node->val == "file_read")
                {
                    std::string line;
                    std::getline(*it->second, line);
                    return RuntimeVal(line);
                }
                if (node->val == "file_write")
                {
                    if (node->children.size() != 2)
                        throw std::runtime_error("file_write() expects stream id and text");
                    EvalFrame textFrame = EvalFrame::make_expr_frame();
                    RuntimeVal textValue = eval(node->children[1].get(), scope, textFrame);
                    auto *text = textValue.as_str();
                    if (!text)
                        throw std::runtime_error("file_write() text must be string");
                    *it->second << text->value;
                    return RuntimeVal(BigDecimal(it->second->good() ? "1" : "0"));
                }
            }
            if (node->val == "message_box" || node->val == "confirm_dialog" ||
                node->val == "open_file_dialog" || node->val == "save_file_dialog" ||
                node->val == "input_dialog")
            {
#ifdef SAND_ENABLE_QT_WIDGETS
                if (node->val == "message_box")
                {
                    if (node->children.size() != 2)
                        throw std::runtime_error("message_box() expects title and text");
                    EvalFrame titleFrame = EvalFrame::make_expr_frame();
                    EvalFrame textFrame = EvalFrame::make_expr_frame();
                    RuntimeVal title = eval(node->children[0].get(), scope, titleFrame);
                    RuntimeVal text = eval(node->children[1].get(), scope, textFrame);
                    auto *titleStr = title.as_str();
                    auto *textStr = text.as_str();
                    if (!titleStr || !textStr)
                        throw std::runtime_error("message_box() title and text must be strings");
                    qtWidgetRuntime.messageBox(titleStr->value, textStr->value);
                    return RuntimeVal();
                }
                if (node->val == "confirm_dialog")
                {
                    if (node->children.size() != 2)
                        throw std::runtime_error("confirm_dialog() expects title and text");
                    EvalFrame titleFrame = EvalFrame::make_expr_frame();
                    EvalFrame textFrame = EvalFrame::make_expr_frame();
                    RuntimeVal title = eval(node->children[0].get(), scope, titleFrame);
                    RuntimeVal text = eval(node->children[1].get(), scope, textFrame);
                    auto *titleStr = title.as_str();
                    auto *textStr = text.as_str();
                    if (!titleStr || !textStr)
                        throw std::runtime_error("confirm_dialog() title and text must be strings");
                    return RuntimeVal(BigDecimal(qtWidgetRuntime.confirmDialog(titleStr->value, textStr->value) ? "1" : "0"));
                }
                if (node->val == "open_file_dialog" || node->val == "save_file_dialog")
                {
                    if (node->children.size() > 1)
                        throw std::runtime_error(node->val + "() expects optional title");
                    std::string title = "Select File";
                    if (node->children.size() == 1)
                    {
                        EvalFrame titleFrame = EvalFrame::make_expr_frame();
                        RuntimeVal titleValue = eval(node->children[0].get(), scope, titleFrame);
                        auto *titleStr = titleValue.as_str();
                        if (!titleStr)
                            throw std::runtime_error(node->val + "() title must be string");
                        title = titleStr->value;
                    }
                    std::string path = node->val == "open_file_dialog"
                                           ? qtWidgetRuntime.openFileDialog(title)
                                           : qtWidgetRuntime.saveFileDialog(title);
                    return RuntimeVal(path);
                }
                if (node->val == "input_dialog")
                {
                    if (node->children.size() != 2)
                        throw std::runtime_error("input_dialog() expects title and prompt");
                    EvalFrame titleFrame = EvalFrame::make_expr_frame();
                    EvalFrame promptFrame = EvalFrame::make_expr_frame();
                    RuntimeVal title = eval(node->children[0].get(), scope, titleFrame);
                    RuntimeVal prompt = eval(node->children[1].get(), scope, promptFrame);
                    auto *titleStr = title.as_str();
                    auto *promptStr = prompt.as_str();
                    if (!titleStr || !promptStr)
                        throw std::runtime_error("input_dialog() title and prompt must be strings");
                    return RuntimeVal(qtWidgetRuntime.inputDialog(titleStr->value, promptStr->value));
                }
#else
                throw std::runtime_error("dialogs require Qt Widgets support");
#endif
            }
            if (node->val == "timer" || node->val == "timer_start" ||
                node->val == "timer_stop" || node->val == "timer_set_interval")
            {
#ifdef SAND_ENABLE_QT_WIDGETS
                    if (node->val == "timer")
                    {
                        if (node->children.size() != 2)
                            throw std::runtime_error("timer() expects interval milliseconds and callback");
                        EvalFrame intervalFrame = EvalFrame::make_expr_frame();
                        RuntimeVal intervalValue = eval(node->children[0].get(), scope, intervalFrame);
                        auto *intervalNumber = intervalValue.as_num();
                        if (!intervalNumber)
                            throw std::runtime_error("timer() interval must be number");
                        size_t interval;
                        if (!safe_to_size_t(intervalNumber->value, interval))
                            throw std::runtime_error("timer() interval must be non-negative");
                        EvalFrame callbackFrame = EvalFrame::make_expr_frame();
                        RuntimeVal callbackValue = eval(node->children[1].get(), scope, callbackFrame);
                        auto *callbackFunc = callbackValue.as_func();
                        if (!callbackFunc)
                            throw std::runtime_error("timer() callback must be function or lambda");
                        FuncT callback = callbackFunc->value;
                        Scope *callbackScope = scope;
                        const std::weak_ptr<void> scopeLifetime = scope->lifetime;
                        int timerId = qtWidgetRuntime.createTimer(
                            static_cast<int>(interval), true,
                            [this, callback, callbackScope, scopeLifetime]()
                            {
                                if (scopeLifetime.expired() || !callback.second)
                                    return;
                                Scope timerScope(callbackScope);
                                EvalFrame timerFrame;
                                eval(callback.second, &timerScope, timerFrame);
                            });
                        return RuntimeVal(BigDecimal(timerId));
                    }
                    if (node->val == "timer_set_interval")
                    {
                        if (node->children.size() != 2)
                            throw std::runtime_error("timer_set_interval() expects timer id and interval");
                        EvalFrame idFrame = EvalFrame::make_expr_frame();
                        RuntimeVal idValue = eval(node->children[0].get(), scope, idFrame);
                        EvalFrame intervalFrame = EvalFrame::make_expr_frame();
                        RuntimeVal intervalValue = eval(node->children[1].get(), scope, intervalFrame);
                        auto *idNumber = idValue.as_num();
                        auto *intervalNumber = intervalValue.as_num();
                        if (!idNumber || !intervalNumber)
                            throw std::runtime_error("timer_set_interval() arguments must be numbers");
                        size_t id, interval;
                        if (!safe_to_size_t(idNumber->value, id) || !safe_to_size_t(intervalNumber->value, interval))
                            throw std::runtime_error("timer_set_interval() invalid timer id or interval");
                        qtWidgetRuntime.setTimerInterval(static_cast<int>(id), static_cast<int>(interval));
                        return RuntimeVal();
                    }
                    if (node->children.size() != 1)
                        throw std::runtime_error(node->val + "() expects timer id");
                    EvalFrame idFrame = EvalFrame::make_expr_frame();
                    RuntimeVal idValue = eval(node->children[0].get(), scope, idFrame);
                    auto *idNumber = idValue.as_num();
                    if (!idNumber)
                        throw std::runtime_error(node->val + "() timer id must be number");
                    size_t id;
                    if (!safe_to_size_t(idNumber->value, id))
                        throw std::runtime_error(node->val + "() invalid timer id");
                    if (node->val == "timer_start")
                        qtWidgetRuntime.startTimer(static_cast<int>(id));
                    else
                        qtWidgetRuntime.stopTimer(static_cast<int>(id));
                    return RuntimeVal();
#else
                    throw std::runtime_error("timers require Qt Widgets support");
#endif
                }
            if (node->val == "sleep")
            {
                if (node->children.size() != 1)
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: sleep() expects 1 argument(ms)\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                EvalFrame arg_frame = EvalFrame::make_expr_frame();
                auto arg = eval(node->children[0].get(), scope, arg_frame);
                auto *numptr = arg.as_num();
                if (!numptr)
                {
                    throw std::runtime_error("sleep() argument must be number");
                }
                size_t ms;
                if (!safe_to_size_t(numptr->value, ms))
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: sleep() invalid millisecond value\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                size_t elapsed = 0;
                while (elapsed < ms)
                {
                    if (worker_cancelled(scope))
                        break;
                    size_t chunk = std::min<size_t>(10, ms - elapsed);
                    std::this_thread::sleep_for(std::chrono::milliseconds(chunk));
                    elapsed += chunk;
                }
                return RuntimeVal();
            }
            if (node->val == "worker_done" || node->val == "wait")
            {
                if (node->children.size() != 1)
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: " << node->val << "() expects one worker task\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                EvalFrame arg_frame = EvalFrame::make_expr_frame();
                RuntimeVal task_value = eval(node->children[0].get(), scope, arg_frame);
                auto *task_ptr = task_value.as_task();
                if (!task_ptr)
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: " << node->val << "() argument must be a worker task\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                const auto task = task_ptr->value;
                if (node->val == "worker_done")
                    return RuntimeVal(BigDecimal(task->done.load(std::memory_order_acquire) ? "1" : "0"));

                {
                    std::lock_guard<std::mutex> joinLock(task->join_mutex);
                    if (task->thread.joinable())
                    {
                        if (task->thread.get_id() == std::this_thread::get_id())
                            throw std::runtime_error("worker cannot wait on itself");
                        task->thread.join();
                    }
                }
                std::exception_ptr failure;
                RuntimeVal result;
                {
                    std::lock_guard<std::mutex> lock(task->mutex);
                    failure = task->failure;
                    result = task->result.clone();
                }
                if (failure)
                    std::rethrow_exception(failure);
                return result;
            }
            if (node->val == "stop_worker" || node->val == "worker_cancelled")
            {
                if (node->val == "worker_cancelled" && node->children.empty())
                {
                    return RuntimeVal(BigDecimal(worker_cancelled(scope) ? "1" : "0"));
                }
                if (node->children.size() != 1)
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: " << node->val << "() expects one worker task\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                EvalFrame arg_frame = EvalFrame::make_expr_frame();
                RuntimeVal task_value = eval(node->children[0].get(), scope, arg_frame);
                auto *task_ptr = task_value.as_task();
                if (!task_ptr)
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: " << node->val << "() argument must be a worker task\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                const auto task = task_ptr->value;
                if (node->val == "stop_worker")
                {
                    task->cancel_requested.store(true, std::memory_order_release);
                    return RuntimeVal(BigDecimal("1"));
                }
                return RuntimeVal(BigDecimal(task->cancel_requested.load(std::memory_order_acquire) ? "1" : "0"));
            }
            if (node->val == "args")
            {
                if (!node->children.empty())
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: args() takes no arguments\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                Array arr;
                for (auto &s : this->cmd_args)
                {
                    arr.push_back(RuntimeVal(s));
                }
                return RuntimeVal(std::move(arr));
            }
            if (node->val == "conc")
            {
                if (node->children.size() != 2)
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: conc() expects exactly two arguments\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                EvalFrame a_frame = EvalFrame::make_expr_frame();
                auto arg0 = eval(node->children[0].get(), scope, a_frame);
                EvalFrame b_frame = EvalFrame::make_expr_frame();
                auto arg1 = eval(node->children[1].get(), scope, b_frame);

                auto *arr0 = arg0.as_array();
                if (!arr0)
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: conc() first argument must be array\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                Array res = arr0->value;
                auto *arr1 = arg1.as_array();
                if (arr1)
                {
                    for (auto &elem : arr1->value)
                    {
                        res.push_back(elem.clone());
                    }
                }
                else
                {
                    res.push_back(arg1.clone());
                }
                return RuntimeVal(std::move(res));
            }
            if (node->val == "len")
            {
                if (node->children.size() != 1)
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: len() expects exactly one argument\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                EvalFrame arg_frame = EvalFrame::make_expr_frame();
                auto arg = eval(node->children[0].get(), scope, arg_frame);
                if (auto *ap = arg.as_array())
                {
                    return RuntimeVal(BigDecimal(std::to_string(ap->value.size())));
                }
                else if (auto *range = arg.as_range())
                {
                    return RuntimeVal(range->size());
                }
                else if (auto *sp = arg.as_str())
                {
                    return RuntimeVal(BigDecimal(std::to_string(sp->value.size())));
                }
                else
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: len() expects array, range, or string\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
            }
            if (node->val == "pi")
            {
                if (!node->children.empty())
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: pi() takes no arguments\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                return RuntimeVal(BigDecimal("3.14159265358979323846264338327950288419716939937510"));
            }
            if (node->val == "csqrt" || node->val == "sqrt")
            {
                if (node->children.size() != 1)
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: sqrt() expects exactly one argument\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                EvalFrame arg_frame = EvalFrame::make_expr_frame();
                auto arg = eval(node->children[0].get(), scope, arg_frame);
                auto *numptr = arg.as_num();
                if (!numptr)
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: sqrt() argument must be number\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                if (numptr->value.compare(BigDecimal("0")) < 0)
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: sqrt() negative input\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                return RuntimeVal(numptr->value.sqrt());
            }
            if (node->val == "abs")
            {
                if (node->children.size() != 1)
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: abs() expects exactly one argument\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                EvalFrame arg_frame = EvalFrame::make_expr_frame();
                auto arg = eval(node->children[0].get(), scope, arg_frame);
                auto *numptr = arg.as_num();
                if (!numptr)
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: abs() argument must be number\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                BigDecimal v = numptr->value;
                v.negative = false;
                return RuntimeVal(std::move(v));
            }
            if (node->val == "cpow" || node->val == "pow")
            {
                if (node->children.size() != 2)
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: pow() expects exactly two arguments(base, exp)\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                EvalFrame a_frame = EvalFrame::make_expr_frame();
                auto arg0 = eval(node->children[0].get(), scope, a_frame);
                EvalFrame b_frame = EvalFrame::make_expr_frame();
                auto arg1 = eval(node->children[1].get(), scope, b_frame);
                auto *base_ptr = arg0.as_num();
                auto *exp_ptr = arg1.as_num();
                if (!base_ptr || !exp_ptr)
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: pow() arguments must be number\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                return RuntimeVal(base_ptr->value.pow(exp_ptr->value));
            }
            if (node->val == "ccbrt" || node->val == "cbrt")
            {
                if (node->children.size() != 1)
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: cbrt() expects exactly one argument\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                EvalFrame arg_frame = EvalFrame::make_expr_frame();
                auto arg = eval(node->children[0].get(), scope, arg_frame);
                auto *numptr = arg.as_num();
                if (!numptr)
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: cbrt() argument must be number\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                return RuntimeVal(numptr->value.cbrt());
            }
            if (node->val == "system")
            {
                if (node->children.size() != 1)
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: system() expects exactly one argument\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                EvalFrame arg_frame = EvalFrame::make_expr_frame();
                auto arg = eval(node->children[0].get(), scope, arg_frame);
                auto *strptr = arg.as_str();
                if (!strptr)
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: system() argument must be string\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                std::system(strptr->value.c_str());
                return RuntimeVal();
            }
            if(node->val == "exit")
            {
                if (node->children.size() > 1)
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: exit() expects zero or one argument\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
                int exitCode = 0;
                if (node->children.size() == 1)
                {
                    EvalFrame arg_frame = EvalFrame::make_expr_frame();
                    auto arg = eval(node->children[0].get(), scope, arg_frame);
                    auto *numPtr = arg.as_num();
                    if (!numPtr)
                    {
                        Console::setColor(Console::Color::Red);
                        std::cerr << "[" << ln << "] Runtime error: exit() argument must be number\n";
                        Console::setColor(Console::Color::Reset);
                        return RuntimeVal();
                    }
                    size_t code;
                    if (!safe_to_size_t(numPtr->value, code))
                    {
                        Console::setColor(Console::Color::Red);
                        std::cerr << "[" << ln << "] Runtime error: exit() invalid exit code\n";
                        Console::setColor(Console::Color::Reset);
                        return RuntimeVal();
                    }
                    exitCode = static_cast<int>(code);
                }
                this->isExit = true;
                this->exitCode = exitCode;
                return RuntimeVal();
            }
            RuntimeVal *functionValue = scope->get(node->val);
            if (!functionValue)
            {
                Console::setColor(Console::Color::Red);
                std::cerr << "[" << ln << "] Runtime error: undefined function: " << node->val << "\n";
                Console::setColor(Console::Color::Reset);
                return RuntimeVal();
            }
            auto fv = functionValue->clone();
            auto *fptr = fv.as_func();
            if (!fptr)
            {
                Console::setColor(Console::Color::Red);
                std::cerr << "[" << ln << "] Runtime error: not a function\n";
                Console::setColor(Console::Color::Reset);
                return RuntimeVal();
            }
            Scope fscope(scope);
            fscope.isolateWrites = fptr->is_worker;
            FuncT &ft = fptr->value;
            std::vector<FuncParamInfo> &params = ft.first;
            ASTNode *func_body = ft.second;
            if (!func_body)
            {
                Console::setColor(Console::Color::Red);
                std::cerr << "[" << ln << "] Runtime error: forward-declared function has no implementation: " << node->val << "\n";
                Console::setColor(Console::Color::Reset);
                return RuntimeVal();
            }

            size_t argCount = node->children.size();
            int variadicIndex = -1;
            for (int pi = 0; pi < (int)params.size(); pi++)
            {
                if (params[pi].name.substr(0, 3) == "...")
                {
                    variadicIndex = pi;
                    break;
                }
            }
            Array restArr;
            for (size_t i = 0; i < argCount; i++)
            {
                EvalFrame arg_frame = EvalFrame::make_expr_frame();
                auto argVal = eval(node->children[i].get(), scope, arg_frame);
                if (variadicIndex != -1 && (int)i >= variadicIndex)
                {
                    restArr.push_back(std::move(argVal));
                }
                else
                {
                    fscope.set(params[i].name, std::move(argVal));
                }
            }
            for (int pi = 0; pi < (int)params.size(); pi++)
            {
                FuncParamInfo &pinfo = params[pi];
                if (pinfo.name.substr(0, 3) == "...")
                {
                    std::string realName = pinfo.name.substr(3);
                    fscope.set(realName, RuntimeVal(std::move(restArr)));
                    continue;
                }
                if ((size_t)pi < argCount && (variadicIndex == -1 || pi < (size_t)variadicIndex))
                {
                    continue;
                }
                if (pinfo.default_expr != nullptr)
                {
                    EvalFrame def_frame = EvalFrame::make_expr_frame();
                    RuntimeVal defVal = eval(pinfo.default_expr, &fscope, def_frame);
                    fscope.set(pinfo.name, std::move(defVal));
                }
                else
                {
                    Console::setColor(Console::Color::Red);
                    std::cerr << "[" << ln << "] Runtime error: function missing argument for '" << pinfo.name << "' (no default value)\n";
                    Console::setColor(Console::Color::Reset);
                    return RuntimeVal();
                }
            }

            if (fptr->is_worker)
            {
                auto task = std::make_shared<WorkerTaskState>();
                auto workerScope = std::make_shared<Scope>();
                std::vector<Scope *> scopeChain;
                for (Scope *current = &fscope; current; current = current->parent)
                    scopeChain.push_back(current);
                for (auto it = scopeChain.rbegin(); it != scopeChain.rend(); ++it)
                {
                    for (const auto &entry : (*it)->vars)
                        workerScope->vars.insert_or_assign(entry.first, entry.second.clone());
                }
                workerScope->vars.insert_or_assign("__worker_task", RuntimeVal(task));

                {
                    std::lock_guard<std::mutex> lock(workerTasksMutex);
                    workerTasks.push_back(task);
                }
                task->thread = std::thread([this, task, workerScope, func_body]()
                {
                    try
                    {
                        EvalFrame workerFrame;
                        eval(func_body, workerScope.get(), workerFrame);
                        std::lock_guard<std::mutex> lock(task->mutex);
                        if (workerFrame.has_return)
                            task->result = std::move(workerFrame.ret_val);
                    }
                    catch (...)
                    {
                        std::lock_guard<std::mutex> lock(task->mutex);
                        task->failure = std::current_exception();
                    }
                    task->done.store(true, std::memory_order_release);
                });
                return RuntimeVal(std::move(task));
            }

            EvalFrame child_frame = frame.make_child();
            eval(func_body, &fscope, child_frame);
            return RuntimeVal(std::move(child_frame.ret_val));
        }
        case ASTNode::RETURN:
        {
            if (node->children.empty())
                frame.ret_val = RuntimeVal();
            else
            {
                EvalFrame expr_frame = EvalFrame::make_expr_frame();
                frame.ret_val = eval(node->children[0].get(), scope, expr_frame);
            }
            frame.has_return = true;
            return frame.ret_val.clone();
        }
        case ASTNode::BREAK:
            frame.break_flag = true;
            return RuntimeVal();
        case ASTNode::CONTINUE:
            frame.continue_flag = true;
            return RuntimeVal();
        default:
            Console::setColor(Console::Color::Red);
            std::cerr << "[" << ln << "] Runtime error: unknown AST node\n";
            Console::setColor(Console::Color::Reset);
            return RuntimeVal();
        }
    }
    catch (std::runtime_error &ex)
    {
        Console::setColor(Console::Color::Red);
        std::cerr << "[" << ln << "] Runtime exception: " << ex.what() << "\n";
        Console::setColor(Console::Color::Reset);
    }
    catch (...)
    {
        Console::setColor(Console::Color::Red);
        std::cerr << "[" << ln << "] Runtime unknown exception\n";
        Console::setColor(Console::Color::Reset);
    }
    return RuntimeVal();
}
