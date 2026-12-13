#ifndef QT_WIDGET_RUNTIME_H
#define QT_WIDGET_RUNTIME_H

#include "RuntimeValue.h"

#include <QApplication>
#include <QAbstractButton>
#include <QAbstractSlider>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDate>
#include <QDateTime>
#include <QDateEdit>
#include <QDateTimeEdit>
#include <QColor>
#include <QByteArray>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QFont>
#include <QIcon>
#include <QDynamicPropertyChangeEvent>
#include <QEvent>
#include <QFontComboBox>
#include <QGraphicsView>
#include <QGroupBox>
#include <QKeySequenceEdit>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QModelIndex>
#include <QListWidget>
#include <QMdiArea>
#include <QObject>
#include <QMetaEnum>
#include <QMetaMethod>
#include <QMetaProperty>
#include <QProgressBar>
#include <QPointer>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollBar>
#include <QSlider>
#include <QSpinBox>
#include <QStandardItem>
#include <QStandardItemModel>
#include <QTableView>
#include <QTextEdit>
#include <QTextBrowser>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTabWidget>
#include <QTimeEdit>
#include <QToolBox>
#include <QToolButton>
#include <QCommandLinkButton>
#include <QColumnView>
#include <QTime>
#include <QTreeView>
#include <QUndoView>
#include <QVariant>
#include <QUrl>
#include <QWidget>
#include <QCalendarWidget>
#include <QDial>
#include <QLCDNumber>
#include <QPlainTextEdit>
#include <QScrollArea>
#include <QSplitter>
#include <QFrame>
#include <QStackedWidget>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QMenuBar>
#include <QToolBar>
#include <QStatusBar>
#include <QPixmap>
#include <QPainter>
#include <QTimer>
#include <QMessageBox>
#include <QFileDialog>
#include <QInputDialog>
#include <QFile>
#include <QTextStream>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QFormLayout>
#include <QLayout>
#include <QSpacerItem>
#include <QSizePolicy>

#ifdef SAND_ENABLE_QT_OPENGL_WIDGETS
#include <QOpenGLWidget>
#endif

#ifdef SAND_ENABLE_QT_QUICK_WIDGETS
#include <QQuickWidget>
#endif

#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <sstream>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace qt_widget_runtime_detail
{
inline QApplication *ensureApplication()
{
    if (auto *application = qobject_cast<QApplication *>(QCoreApplication::instance()))
        return application;
    if (QCoreApplication::instance())
        throw std::runtime_error("Qt Widgets requires QApplication");

    QCoreApplication::addLibraryPath("C:/Qt/6.12.0/mingw_64/plugins");
    QCoreApplication::addLibraryPath("C:/Qt/6.12.0/plugins");
    QCoreApplication::addLibraryPath(".");

    static int argc = 1;
    static char applicationName[] = "SandScript";
    static char *argv[] = {applicationName, nullptr};
    static std::unique_ptr<QApplication> ownedApplication =
        std::make_unique<QApplication>(argc, argv);
    return ownedApplication.get();
}

inline QVariant toVariant(const RuntimeVal &value)
{
    if (const auto *number = value.as_num())
    {
        bool ok = false;
        const double converted = QString::fromStdString(number->value.to_string()).toDouble(&ok);
        if (!ok)
            throw std::runtime_error("widget property number is outside Qt's supported range");
        return converted;
    }
    if (const auto *string = value.as_str())
        return QString::fromStdString(string->value);
    if (const auto *array = value.as_array())
    {
        QVariantList items;
        for (const auto &item : array->value)
            items.push_back(toVariant(item));
        return items;
    }
    if (const auto *dict = value.as_dict())
    {
        QVariantMap items;
        for (const auto &item : dict->value)
        {
            const auto *key = item.first.as_str();
            if (!key)
                throw std::runtime_error("Qt map properties require string keys");
            items.insert(QString::fromStdString(key->value), toVariant(item.second));
        }
        return items;
    }
    if (value.type() == RtKind::NULL_VALUE)
        return QVariant();
    throw std::runtime_error("Qt properties support only SandScript number, string, array, dict, and null values");
}

inline int toInt(const RuntimeVal &value, const std::string &name);
inline double toDouble(const RuntimeVal &value, const std::string &name);
inline bool toBool(const RuntimeVal &value, const std::string &name);

inline QVariant convertToMetaType(const RuntimeVal &value, QMetaType targetType,
                                  const QMetaObject *metaObject = nullptr,
                                  QMetaEnum propertyEnum = QMetaEnum())
{
    const int typeId = targetType.id();
    if (targetType.flags().testFlag(QMetaType::IsEnumeration))
    {
        int enumValue = 0;
        if (const auto *number = value.as_num())
        {
            bool ok = false;
            enumValue = QString::fromStdString(number->value.to_string()).toInt(&ok);
            if (!ok)
                throw std::runtime_error("Qt enum value must be an integer");
        }
        else if (const auto *string = value.as_str())
        {
            if (!metaObject)
                throw std::runtime_error("Qt enum string cannot be resolved without widget metadata");
            const QByteArray typeName = targetType.name();
            QMetaEnum found = propertyEnum;
            for (int i = 0; i < metaObject->enumeratorCount(); ++i)
            {
                const QMetaEnum candidate = metaObject->enumerator(i);
                if (!found.isValid() &&
                    (typeName.endsWith(candidate.name()) ||
                     (candidate.isFlag() && typeName.endsWith("Flags") &&
                      QByteArray(candidate.scope()) == QByteArray("Qt"))))
                {
                    found = candidate;
                }
            }
            if (!found.isValid())
                throw std::runtime_error("Qt enum metadata is unavailable for '" +
                                         std::string(typeName.constData()) + "'");
            bool ok = false;
            if (found.isFlag())
            {
                const QStringList keys = QString::fromStdString(string->value).split('|');
                for (const QString &key : keys)
                {
                    const int part = found.keyToValue(key.trimmed().toLatin1().constData(), &ok);
                    if (!ok)
                        throw std::runtime_error("unknown Qt enum/flag value '" + key.toStdString() + "'");
                    enumValue |= part;
                }
            }
            else
            {
                enumValue = found.keyToValue(string->value.c_str(), &ok);
                if (!ok)
                    throw std::runtime_error("unknown Qt enum value '" + string->value + "'");
            }
        }
        else if (const auto *array = value.as_array())
        {
            if (!metaObject)
                throw std::runtime_error("Qt flag array cannot be resolved without widget metadata");
            const QByteArray typeName = targetType.name();
            QMetaEnum found = propertyEnum;
            for (int i = 0; !found.isValid() && i < metaObject->enumeratorCount(); ++i)
            {
                const QMetaEnum candidate = metaObject->enumerator(i);
                if (typeName.endsWith(candidate.name()) ||
                    (candidate.isFlag() && typeName.endsWith("Flags") &&
                     QByteArray(candidate.scope()) == QByteArray("Qt")))
                    found = candidate;
            }
            if (!found.isValid() || !found.isFlag())
                throw std::runtime_error("Qt property type is not a flag set");
            for (const auto &item : array->value)
            {
                const auto *key = item.as_str();
                if (!key)
                    throw std::runtime_error("Qt flag arrays must contain enum-name strings");
                bool ok = false;
                const int part = found.keyToValue(key->value.c_str(), &ok);
                if (!ok)
                    throw std::runtime_error("unknown Qt flag value '" + key->value + "'");
                enumValue |= part;
            }
        }
        else
            throw std::runtime_error("Qt enum properties require a number or enum-name string");
        return QVariant(targetType, &enumValue);
    }

    if (typeId == QMetaType::QPoint || typeId == QMetaType::QPointF ||
        typeId == QMetaType::QSize || typeId == QMetaType::QSizeF ||
        targetType == QMetaType::fromType<QMargins>() || typeId == QMetaType::QRect ||
        typeId == QMetaType::QRectF)
    {
        const auto *array = value.as_array();
        if (!array)
            throw std::runtime_error("Qt geometry properties require an array of numeric components");
        const auto integerComponent = [&](size_t index)
        {
            return toInt(array->value[index], "geometry component");
        };
        const auto realComponent = [&](size_t index)
        {
            return toDouble(array->value[index], "geometry component");
        };
        if (typeId == QMetaType::QPoint && array->value.size() == 2)
            return QVariant::fromValue(QPoint(integerComponent(0), integerComponent(1)));
        if (typeId == QMetaType::QSize && array->value.size() == 2)
            return QVariant::fromValue(QSize(integerComponent(0), integerComponent(1)));
        if (targetType == QMetaType::fromType<QMargins>() && array->value.size() == 4)
            return QVariant::fromValue(QMargins(integerComponent(0), integerComponent(1),
                                                integerComponent(2), integerComponent(3)));
        if (typeId == QMetaType::QRect && array->value.size() == 4)
            return QVariant::fromValue(QRect(integerComponent(0), integerComponent(1),
                                             integerComponent(2), integerComponent(3)));
        if (typeId == QMetaType::QPointF && array->value.size() == 2)
            return QVariant::fromValue(QPointF(realComponent(0), realComponent(1)));
        if (typeId == QMetaType::QSizeF && array->value.size() == 2)
            return QVariant::fromValue(QSizeF(realComponent(0), realComponent(1)));
        if (typeId == QMetaType::QRectF && array->value.size() == 4)
            return QVariant::fromValue(QRectF(realComponent(0), realComponent(1),
                                              realComponent(2), realComponent(3)));
        throw std::runtime_error("Qt geometry property has the wrong number of components");
    }

    if (const auto *string = value.as_str())
    {
        const QString text = QString::fromStdString(string->value);
        if (typeId == QMetaType::QDate)
        {
            const QDate date = QDate::fromString(text, Qt::ISODate);
            if (!date.isValid())
                throw std::runtime_error("Qt date properties require ISO date strings");
            return QVariant::fromValue(date);
        }
        if (typeId == QMetaType::QTime)
        {
            const QTime time = QTime::fromString(text, Qt::ISODateWithMs);
            if (!time.isValid())
                throw std::runtime_error("Qt time properties require ISO time strings");
            return QVariant::fromValue(time);
        }
        if (typeId == QMetaType::QDateTime)
        {
            const QDateTime dateTime = QDateTime::fromString(text, Qt::ISODateWithMs);
            if (!dateTime.isValid())
                throw std::runtime_error("Qt datetime properties require ISO-8601 strings");
            return QVariant::fromValue(dateTime);
        }
        if (typeId == QMetaType::QColor)
        {
            const QColor color(text);
            if (!color.isValid())
                throw std::runtime_error("invalid Qt color string");
            return QVariant::fromValue(color);
        }
        if (typeId == QMetaType::QUrl)
            return QVariant::fromValue(QUrl(text));
        if (typeId == QMetaType::QKeySequence)
            return QVariant::fromValue(QKeySequence::fromString(text, QKeySequence::PortableText));
        if (typeId == QMetaType::QFont)
        {
            throw std::runtime_error("Qt font properties require a dictionary value");
        }
        if (typeId == QMetaType::QPixmap)
        {
            QPixmap pixmap(text);
            if (pixmap.isNull())
                throw std::runtime_error("cannot load Qt pixmap from '" + string->value + "'");
            return QVariant::fromValue(pixmap);
        }
        if (typeId == QMetaType::QIcon)
            return QVariant::fromValue(QIcon(text));
    }

    if (targetType == QMetaType::fromType<QStringList>())
    {
        const auto *array = value.as_array();
        if (!array)
            throw std::runtime_error("Qt string-list properties require an array of strings");
        QStringList strings;
        for (const auto &item : array->value)
        {
            const auto *string = item.as_str();
            if (!string)
                throw std::runtime_error("Qt string-list properties require an array of strings");
            strings.push_back(QString::fromStdString(string->value));
        }
        return strings;
    }
    if (typeId == QMetaType::QFont)
    {
        const auto *dict = value.as_dict();
        if (!dict)
            throw std::runtime_error("Qt font properties require a dictionary");
        QFont font;
        const auto getString = [&](const char *key)
        {
            const auto it = dict->value.find(RuntimeVal(std::string(key)));
            if (it == dict->value.end())
                return std::string();
            const auto *string = it->second.as_str();
            if (!string)
                throw std::runtime_error(std::string("Qt font field '") + key + "' must be a string");
            return string->value;
        };
        const auto getNumber = [&](const char *key, int defaultValue)
        {
            const auto it = dict->value.find(RuntimeVal(std::string(key)));
            if (it == dict->value.end())
                return defaultValue;
            return toInt(it->second, std::string("font.") + key);
        };
        const auto getBoolean = [&](const char *key, bool defaultValue)
        {
            const auto it = dict->value.find(RuntimeVal(std::string(key)));
            if (it == dict->value.end())
                return defaultValue;
            return toBool(it->second, std::string("font.") + key);
        };
        const std::string family = getString("family");
        if (!family.empty())
            font.setFamily(QString::fromStdString(family));
        if (dict->value.find(RuntimeVal(std::string("pointSize"))) != dict->value.end())
            font.setPointSize(getNumber("pointSize", font.pointSize()));
        if (dict->value.find(RuntimeVal(std::string("weight"))) != dict->value.end())
            font.setWeight(static_cast<QFont::Weight>(getNumber("weight", font.weight())));
        font.setItalic(getBoolean("italic", font.italic()));
        font.setBold(getBoolean("bold", font.bold()));
        font.setUnderline(getBoolean("underline", font.underline()));
        font.setStrikeOut(getBoolean("strikeOut", font.strikeOut()));
        font.setFixedPitch(getBoolean("fixedPitch", font.fixedPitch()));
        return QVariant::fromValue(font);
    }

    QVariant converted = toVariant(value);
    if (converted.metaType() != targetType && !converted.convert(targetType))
        throw std::runtime_error("SandScript value cannot be converted to Qt property type '" +
                                 std::string(targetType.name()) + "'");
    return converted;
}

inline RuntimeVal fromVariant(const QVariant &value)
{
    if (!value.isValid() || value.metaType().id() == QMetaType::Void)
        return RuntimeVal();
    if (value.metaType().id() == QMetaType::Bool)
        return RuntimeVal(BigDecimal(value.toBool() ? 1 : 0));
    if (value.metaType() == QMetaType::fromType<QMargins>())
    {
        const QMargins margins = value.value<QMargins>();
        return RuntimeVal(Array{RuntimeVal(BigDecimal(margins.left())), RuntimeVal(BigDecimal(margins.top())),
                                RuntimeVal(BigDecimal(margins.right())), RuntimeVal(BigDecimal(margins.bottom()))});
    }
    switch (value.metaType().id())
    {
    case QMetaType::Int:
    case QMetaType::UInt:
    case QMetaType::LongLong:
    case QMetaType::ULongLong:
    case QMetaType::Short:
    case QMetaType::UShort:
    case QMetaType::Char:
    case QMetaType::UChar:
    case QMetaType::Float:
    case QMetaType::Double:
        return RuntimeVal(BigDecimal(QString::number(value.toDouble(), 'g', 15).toStdString()));
    case QMetaType::QString:
    case QMetaType::QByteArray:
        return RuntimeVal(value.toString().toStdString());
    case QMetaType::QStringList:
    {
        Array items;
        for (const auto &item : value.toStringList())
            items.emplace_back(item.toStdString());
        return RuntimeVal(std::move(items));
    }
    case QMetaType::QVariantList:
    {
        Array items;
        for (const auto &item : value.toList())
            items.push_back(fromVariant(item));
        return RuntimeVal(std::move(items));
    }
    case QMetaType::QVariantMap:
    {
        DictValue::Dict items;
        const QVariantMap map = value.toMap();
        for (auto it = map.cbegin(); it != map.cend(); ++it)
            items.emplace(RuntimeVal(it.key().toStdString()), fromVariant(it.value()));
        return RuntimeVal(std::move(items));
    }
    case QMetaType::QDate:
        return RuntimeVal(value.toDate().toString(Qt::ISODate).toStdString());
    case QMetaType::QTime:
        return RuntimeVal(value.toTime().toString(Qt::ISODateWithMs).toStdString());
    case QMetaType::QDateTime:
        return RuntimeVal(value.toDateTime().toString(Qt::ISODateWithMs).toStdString());
    case QMetaType::QColor:
        return RuntimeVal(value.value<QColor>().name(QColor::HexArgb).toStdString());
    case QMetaType::QPoint:
    {
        const QPoint point = value.toPoint();
        return RuntimeVal(Array{RuntimeVal(BigDecimal(point.x())), RuntimeVal(BigDecimal(point.y()))});
    }
    case QMetaType::QSize:
    {
        const QSize size = value.toSize();
        return RuntimeVal(Array{RuntimeVal(BigDecimal(size.width())), RuntimeVal(BigDecimal(size.height()))});
    }
    case QMetaType::QRect:
    {
        const QRect rect = value.toRect();
        return RuntimeVal(Array{RuntimeVal(BigDecimal(rect.x())), RuntimeVal(BigDecimal(rect.y())),
                                RuntimeVal(BigDecimal(rect.width())), RuntimeVal(BigDecimal(rect.height()))});
    }
    case QMetaType::QPointF:
    {
        const QPointF point = value.toPointF();
        return RuntimeVal(Array{RuntimeVal(BigDecimal(QString::number(point.x(), 'g', 15).toStdString())),
                                RuntimeVal(BigDecimal(QString::number(point.y(), 'g', 15).toStdString()))});
    }
    case QMetaType::QSizeF:
    {
        const QSizeF size = value.toSizeF();
        return RuntimeVal(Array{RuntimeVal(BigDecimal(QString::number(size.width(), 'g', 15).toStdString())),
                                RuntimeVal(BigDecimal(QString::number(size.height(), 'g', 15).toStdString()))});
    }
    case QMetaType::QRectF:
    {
        const QRectF rect = value.toRectF();
        return RuntimeVal(Array{RuntimeVal(BigDecimal(QString::number(rect.x(), 'g', 15).toStdString())),
                                RuntimeVal(BigDecimal(QString::number(rect.y(), 'g', 15).toStdString())),
                                RuntimeVal(BigDecimal(QString::number(rect.width(), 'g', 15).toStdString())),
                                RuntimeVal(BigDecimal(QString::number(rect.height(), 'g', 15).toStdString()))});
    }
    case QMetaType::QUrl:
        return RuntimeVal(value.toUrl().toString().toStdString());
    case QMetaType::QKeySequence:
        return RuntimeVal(value.value<QKeySequence>().toString(QKeySequence::PortableText).toStdString());
    default:
        break;
    }
    if (value.metaType() == QMetaType::fromType<QFont>())
    {
        const QFont font = value.value<QFont>();
        DictValue::Dict fields;
        fields.emplace(RuntimeVal("family"), RuntimeVal(font.family().toStdString()));
        fields.emplace(RuntimeVal("pointSize"), RuntimeVal(BigDecimal(font.pointSize())));
        fields.emplace(RuntimeVal("weight"), RuntimeVal(BigDecimal(font.weight())));
        fields.emplace(RuntimeVal("italic"), RuntimeVal(BigDecimal(font.italic() ? 1 : 0)));
        fields.emplace(RuntimeVal("bold"), RuntimeVal(BigDecimal(font.bold() ? 1 : 0)));
        fields.emplace(RuntimeVal("underline"), RuntimeVal(BigDecimal(font.underline() ? 1 : 0)));
        fields.emplace(RuntimeVal("strikeOut"), RuntimeVal(BigDecimal(font.strikeOut() ? 1 : 0)));
        fields.emplace(RuntimeVal("fixedPitch"), RuntimeVal(BigDecimal(font.fixedPitch() ? 1 : 0)));
        return RuntimeVal(std::move(fields));
    }
    if (value.metaType().flags().testFlag(QMetaType::IsEnumeration))
        return RuntimeVal(BigDecimal(value.toInt()));
    throw std::runtime_error("Qt value of type '" + std::string(value.metaType().name()) +
                             "' has no SandScript natural representation");
}

inline int toInt(const RuntimeVal &value, const std::string &name)
{
    const auto *number = value.as_num();
    if (!number)
        throw std::runtime_error("widget property '" + name + "' requires a number");

    bool ok = false;
    const int converted = QString::fromStdString(number->value.to_string()).toInt(&ok);
    if (!ok)
        throw std::runtime_error("widget property '" + name + "' requires an integer");
    return converted;
}

inline double toDouble(const RuntimeVal &value, const std::string &name)
{
    const auto *number = value.as_num();
    if (!number)
        throw std::runtime_error("widget property '" + name + "' requires a number");
    bool ok = false;
    const double converted = QString::fromStdString(number->value.to_string()).toDouble(&ok);
    if (!ok)
        throw std::runtime_error("widget property '" + name + "' is outside Qt's supported range");
    return converted;
}

inline bool toBool(const RuntimeVal &value, const std::string &name)
{
    const auto *number = value.as_num();
    if (!number)
        throw std::runtime_error("widget property '" + name + "' requires a number");
    return number->value != BigDecimal(0);
}
}

class SandCanvasWidget : public QWidget
{
public:
    explicit SandCanvasWidget(QWidget *parent = nullptr) : QWidget(parent) {}

    void setBackground(const RuntimeVal &value)
    {
        if (auto *string = value.as_str())
            background = QColor(QString::fromStdString(string->value));
        update();
    }

    void drawLine(const RuntimeVal &value);
    void drawRect(const RuntimeVal &value);
    void drawText(const RuntimeVal &value);

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.fillRect(rect(), background);
        for (const auto &line : lines)
            painter.drawLine(line);
        for (const auto &rectangle : rectangles)
            painter.drawRect(rectangle);
        for (const auto &text : texts)
            painter.drawText(text.first, text.second);
    }

private:
    QColor background = Qt::white;
    std::vector<QLine> lines;
    std::vector<QRect> rectangles;
    std::vector<std::pair<QPoint, QString>> texts;
};

inline void SandCanvasWidget::drawLine(const RuntimeVal &value)
{
    auto *array = value.as_array();
    if (!array || array->value.size() != 4)
        throw std::runtime_error("drawLine requires [x1,y1,x2,y2]");
    lines.push_back(QLine(
        qt_widget_runtime_detail::toInt(array->value[0], "drawLine"),
        qt_widget_runtime_detail::toInt(array->value[1], "drawLine"),
        qt_widget_runtime_detail::toInt(array->value[2], "drawLine"),
        qt_widget_runtime_detail::toInt(array->value[3], "drawLine")));
    update();
}

inline void SandCanvasWidget::drawRect(const RuntimeVal &value)
{
    auto *array = value.as_array();
    if (!array || array->value.size() != 4)
        throw std::runtime_error("drawRect requires [x,y,width,height]");
    rectangles.push_back(QRect(
        qt_widget_runtime_detail::toInt(array->value[0], "drawRect"),
        qt_widget_runtime_detail::toInt(array->value[1], "drawRect"),
        qt_widget_runtime_detail::toInt(array->value[2], "drawRect"),
        qt_widget_runtime_detail::toInt(array->value[3], "drawRect")));
    update();
}

inline void SandCanvasWidget::drawText(const RuntimeVal &value)
{
    auto *array = value.as_array();
    if (!array || array->value.size() != 3)
        throw std::runtime_error("drawText requires [x,y,text]");
    auto *text = array->value[2].as_str();
    if (!text)
        throw std::runtime_error("drawText text must be a string");
    texts.push_back({
        QPoint(qt_widget_runtime_detail::toInt(array->value[0], "drawText"),
               qt_widget_runtime_detail::toInt(array->value[1], "drawText")),
        QString::fromStdString(text->value)});
    update();
}

class SandQtSignalRelay : public QObject
{
    Q_OBJECT

public:
    explicit SandQtSignalRelay(std::function<void(const std::vector<RuntimeVal> &)> callback,
                               QObject *parent);

public slots:
    void relay();
    void relayBool(bool value);
    void relayInt(int value);
    void relayDouble(double value);
    void relayString(const QString &value);
    void relayByteArray(const QByteArray &value);
    void relayStringList(const QStringList &value);
    void relayVariant(const QVariant &value);
    void relayDate(const QDate &value);
    void relayTime(const QTime &value);
    void relayDateTime(const QDateTime &value);
    void relayFont(const QFont &value);
    void relayKeySequence(const QKeySequence &value);
    void relayModelIndex(const QModelIndex &value);
    void relayTwoInts(int first, int second);
    void relayTwoStrings(const QString &first, const QString &second);
    void relayFourInts(int first, int second, int third, int fourth);
    void relayTwoModelIndexes(const QModelIndex &first, const QModelIndex &second);

private:
    void dispatch(std::vector<RuntimeVal> arguments);
    std::function<void(const std::vector<RuntimeVal> &)> callback;
};

class QtWidgetRuntime
{
public:
    QtWidgetRuntime() : eventWatcher(std::make_unique<EventWatcher>()) {}
    ~QtWidgetRuntime()
    {
        for (const auto &widget : rootWidgets)
            delete widget.data();
    }

    QtWidgetRuntime(const QtWidgetRuntime &) = delete;
    QtWidgetRuntime &operator=(const QtWidgetRuntime &) = delete;

    int createTimer(int intervalMs, bool repeated, std::function<void()> callback)
    {
        qt_widget_runtime_detail::ensureApplication();
        int id = nextTimerId++;
        auto timer = std::make_shared<QTimer>();
        timer->setInterval(std::max(0, intervalMs));
        if (!repeated)
            timer->setSingleShot(true);
        QObject::connect(timer.get(), &QTimer::timeout, timer.get(), [callback]() { callback(); });
        timers[id] = std::move(timer);
        timers[id]->start();
        return id;
    }

    void startTimer(int id)
    {
        auto it = timers.find(id);
        if (it == timers.end())
            throw std::runtime_error("unknown timer id");
        it->second->start();
    }

    void stopTimer(int id)
    {
        auto it = timers.find(id);
        if (it == timers.end())
            throw std::runtime_error("unknown timer id");
        it->second->stop();
    }

    void setTimerInterval(int id, int intervalMs)
    {
        auto it = timers.find(id);
        if (it == timers.end())
            throw std::runtime_error("unknown timer id");
        it->second->setInterval(std::max(0, intervalMs));
    }

    QWidget *createWidget(const std::string &type, QWidget *parent = nullptr)
    {
        qt_widget_runtime_detail::ensureApplication();

        if (type == "VerticalLayout" || type == "HorizontalLayout" ||
            type == "GridLayout" || type == "FormLayout")
        {
            QWidget *layoutHost = parent ? parent : new QWidget();
            if (layoutHost->layout())
                throw std::runtime_error("a widget can have only one layout");
            if (type == "VerticalLayout")
                layoutHost->setLayout(new QVBoxLayout());
            else if (type == "HorizontalLayout")
                layoutHost->setLayout(new QHBoxLayout());
            else if (type == "GridLayout")
                layoutHost->setLayout(new QGridLayout());
            else
                layoutHost->setLayout(new QFormLayout());
            layoutHost->setProperty("sandLayoutContainer", true);
            if (!parent)
            {
                layoutHost->resize(640, 480);
                rootWidgets.emplace_back(layoutHost);
            }
            return layoutHost;
        }

        QWidget *widget = nullptr;
        if (type == "Window")
            widget = new QWidget(parent, parent ? Qt::Widget : Qt::Window);
        else if (type == "Widget")
            widget = new QWidget(parent);
        else if (type == "Label")
            widget = new QLabel(parent);
        else if (type == "Button")
            widget = new QPushButton(parent);
        else if (type == "ToolButton")
            widget = new QToolButton(parent);
        else if (type == "CommandLinkButton")
            widget = new QCommandLinkButton(parent);
        else if (type == "DialogButtonBox")
            widget = new QDialogButtonBox(parent);
        else if (type == "TextBox")
            widget = new QLineEdit(parent);
        else if (type == "TextArea")
            widget = new QTextEdit(parent);
        else if (type == "TextBrowser")
            widget = new QTextBrowser(parent);
        else if (type == "CheckBox")
            widget = new QCheckBox(parent);
        else if (type == "RadioButton")
            widget = new QRadioButton(parent);
        else if (type == "ComboBox")
            widget = new QComboBox(parent);
        else if (type == "Slider")
            widget = new QSlider(Qt::Horizontal, parent);
        else if (type == "ProgressBar")
            widget = new QProgressBar(parent);
        else if (type == "SpinBox")
            widget = new QSpinBox(parent);
        else if (type == "DoubleSpinBox")
            widget = new QDoubleSpinBox(parent);
        else if (type == "TimeEdit")
            widget = new QTimeEdit(parent);
        else if (type == "DateTimeEdit")
            widget = new QDateTimeEdit(parent);
        else if (type == "FontComboBox")
            widget = new QFontComboBox(parent);
        else if (type == "KeySequenceEdit")
            widget = new QKeySequenceEdit(parent);
        else if (type == "HorizontalScrollBar")
            widget = new QScrollBar(Qt::Horizontal, parent);
        else if (type == "VerticalScrollBar")
            widget = new QScrollBar(Qt::Vertical, parent);
        else if (type == "HorizontalSlider")
            widget = new QSlider(Qt::Horizontal, parent);
        else if (type == "VerticalSlider")
            widget = new QSlider(Qt::Vertical, parent);
        else if (type == "GroupBox")
            widget = new QGroupBox(parent);
        else if (type == "ListView" || type == "ModelListView")
            widget = new QListView(parent);
        else if (type == "TableWidget")
            widget = new QTableWidget(parent);
        else if (type == "DateEdit")
            widget = new QDateEdit(parent);
        else if (type == "ListWidget")
            widget = new QListWidget(parent);
        else if (type == "TreeView" || type == "ModelTreeView")
            widget = new QTreeView(parent);
        else if (type == "TableView")
            widget = new QTableView(parent);
        else if (type == "ColumnView")
            widget = new QColumnView(parent);
        else if (type == "UndoView")
            widget = new QUndoView(parent);
        else if (type == "TreeWidget")
            widget = new QTreeWidget(parent);
        else if (type == "TabWidget")
            widget = new QTabWidget(parent);
        else if (type == "ToolBox")
            widget = new QToolBox(parent);
        else if (type == "MdiArea")
            widget = new QMdiArea(parent);
        else if (type == "DockWidget")
            widget = new QDockWidget(parent);
        else if (type == "ScrollArea")
            widget = new QScrollArea(parent);
        else if (type == "Splitter")
            widget = new QSplitter(parent);
        else if (type == "Frame")
            widget = new QFrame(parent);
        else if (type == "Dial")
            widget = new QDial(parent);
        else if (type == "LCDNumber")
            widget = new QLCDNumber(parent);
        else if (type == "Calendar")
            widget = new QCalendarWidget(parent);
        else if (type == "PlainText")
            widget = new QPlainTextEdit(parent);
        else if (type == "StackWidget")
            widget = new QStackedWidget(parent);
        else if (type == "MenuBar")
            widget = new QMenuBar(parent);
        else if (type == "ToolBar")
            widget = new QToolBar(parent);
        else if (type == "StatusBar")
            widget = new QStatusBar(parent);
        else if (type == "GraphicsView")
            widget = new QGraphicsView(parent);
        else if (type == "HorizontalLine" || type == "VerticalLine")
        {
            auto *line = new QFrame(parent);
            line->setFrameShape(type == "HorizontalLine" ? QFrame::HLine : QFrame::VLine);
            line->setFrameShadow(QFrame::Sunken);
            widget = line;
        }
        else if (type == "HorizontalSpacer" || type == "VerticalSpacer")
        {
            widget = new QWidget(parent);
            widget->hide();
            widget->setProperty("sandSpacer", type == "HorizontalSpacer" ? "horizontal" : "vertical");
            widget->setSizePolicy(type == "HorizontalSpacer" ? QSizePolicy::Expanding : QSizePolicy::Minimum,
                                  type == "VerticalSpacer" ? QSizePolicy::Expanding : QSizePolicy::Minimum);
        }
#ifdef SAND_ENABLE_QT_OPENGL_WIDGETS
        else if (type == "OpenGLWidget")
            widget = new QOpenGLWidget(parent);
#else
        else if (type == "OpenGLWidget")
            throw std::runtime_error("OpenGLWidget is unavailable; rebuild with Qt6 OpenGLWidgets");
#endif
#ifdef SAND_ENABLE_QT_QUICK_WIDGETS
        else if (type == "QuickWidget" || type == "QmlWidget")
            widget = new QQuickWidget(parent);
#else
        else if (type == "QuickWidget" || type == "QmlWidget")
            throw std::runtime_error("QuickWidget is unavailable; rebuild with Qt6 QuickWidgets");
#endif
        else if (type == "Image")
            widget = new QLabel(parent);
        else if (type == "Canvas")
            widget = new SandCanvasWidget(parent);
        else
            throw std::runtime_error("unknown Qt widget type '" + type + "'");

        if (type == "ListView" || type == "ModelListView" || type == "TreeView" ||
            type == "ModelTreeView" || type == "TableView" || type == "ColumnView")
        {
            auto *model = new QStandardItemModel(widget);
            model->setColumnCount(1);
            qobject_cast<QAbstractItemView *>(widget)->setModel(model);
        }

        if (!parent)
        {
            if (type == "Window" || widget->property("sandLayoutContainer").toBool())
                widget->resize(640, 480);
            rootWidgets.emplace_back(widget);
        }
        return widget;
    }

    RuntimeVal invokeMethod(QWidget *widget, const std::string &name,
                            const std::vector<RuntimeVal> &arguments) const
    {
        if (!widget)
            throw std::runtime_error("cannot invoke a method on a null widget");
        const QMetaObject *metaObject = widget->metaObject();
        std::string conversionError;
        bool foundName = false;
        for (int i = 0; i < metaObject->methodCount(); ++i)
        {
            const QMetaMethod method = metaObject->method(i);
            if (method.name().toStdString() != name ||
                (method.methodType() != QMetaMethod::Slot && method.methodType() != QMetaMethod::Method) ||
                method.access() != QMetaMethod::Public)
                continue;
            foundName = true;
            if (static_cast<size_t>(method.parameterCount()) != arguments.size())
                continue;
            if (arguments.size() > 10)
                throw std::runtime_error("Qt methods support at most 10 SandScript arguments");

            std::vector<QVariant> converted;
            std::vector<QGenericArgument> genericArguments;
            converted.reserve(arguments.size());
            genericArguments.reserve(arguments.size());
            try
            {
                for (int arg = 0; arg < method.parameterCount(); ++arg)
                {
                    converted.push_back(qt_widget_runtime_detail::convertToMetaType(
                        arguments[static_cast<size_t>(arg)], method.parameterMetaType(arg), metaObject));
                    genericArguments.emplace_back(method.parameterMetaType(arg).name(),
                                                  converted.back().data());
                }
            }
            catch (const std::exception &error)
            {
                conversionError = error.what();
                continue;
            }

            QGenericReturnArgument returnArgument;
            QVariant returnValue;
            const QMetaType returnType = method.returnMetaType();
            if (returnType.isValid() && returnType.id() != QMetaType::Void)
            {
                returnValue = QVariant(returnType, nullptr);
                returnArgument = QGenericReturnArgument(returnType.name(), returnValue.data());
            }
            const auto argAt = [&genericArguments](size_t index) -> QGenericArgument
            {
                return index < genericArguments.size() ? genericArguments[index] : QGenericArgument();
            };
            const bool invoked = method.invoke(
                widget, Qt::DirectConnection, returnArgument,
                argAt(0), argAt(1), argAt(2), argAt(3), argAt(4),
                argAt(5), argAt(6), argAt(7), argAt(8), argAt(9));
            if (!invoked)
                throw std::runtime_error("Qt refused to invoke public method '" + name + "'");
            return qt_widget_runtime_detail::fromVariant(returnValue);
        }
        if (!foundName)
            throw std::runtime_error("widget has no public Qt slot or invokable method '" + name + "'");
        if (!conversionError.empty())
            throw std::runtime_error("cannot invoke Qt method '" + name + "': " + conversionError);
        throw std::runtime_error("no overload of Qt method '" + name + "' accepts " +
                                 std::to_string(arguments.size()) + " arguments");
    }

    RuntimeVal propertyValue(QWidget *widget, const std::string &name) const
    {
        if (!widget)
            throw std::runtime_error("cannot read a property from a null widget");
        if (name == "pixmap")
        {
            const QVariant source = widget->property("_sandSource_pixmap");
            if (source.isValid())
                return RuntimeVal(source.toString().toStdString());
        }
        if (name == "x")
            return RuntimeVal(BigDecimal(widget->x()));
        if (name == "y")
            return RuntimeVal(BigDecimal(widget->y()));
        if (name == "width" || name == "weith")
            return RuntimeVal(BigDecimal(widget->width()));
        if (name == "height")
            return RuntimeVal(BigDecimal(widget->height()));
        if (name == "isShow" || name == "visible")
            return RuntimeVal(BigDecimal(widget->isVisible() ? 1 : 0));
        if (name == "enabled")
            return RuntimeVal(BigDecimal(widget->isEnabled() ? 1 : 0));
        if (name == "title")
            return RuntimeVal(widget->windowTitle().toStdString());
        if (name == "text")
        {
            if (auto *label = qobject_cast<QLabel *>(widget))
                return RuntimeVal(label->text().toStdString());
            if (auto *button = qobject_cast<QPushButton *>(widget))
                return RuntimeVal(button->text().toStdString());
            if (auto *lineEdit = qobject_cast<QLineEdit *>(widget))
                return RuntimeVal(lineEdit->text().toStdString());
            if (auto *textEdit = qobject_cast<QTextEdit *>(widget))
                return RuntimeVal(textEdit->toPlainText().toStdString());
            if (auto *plainText = qobject_cast<QPlainTextEdit *>(widget))
                return RuntimeVal(plainText->toPlainText().toStdString());
            if (auto *checkBox = qobject_cast<QCheckBox *>(widget))
                return RuntimeVal(checkBox->text().toStdString());
            if (auto *radioButton = qobject_cast<QRadioButton *>(widget))
                return RuntimeVal(radioButton->text().toStdString());
            if (auto *button = qobject_cast<QAbstractButton *>(widget))
                return RuntimeVal(button->text().toStdString());
            if (auto *groupBox = qobject_cast<QGroupBox *>(widget))
                return RuntimeVal(groupBox->title().toStdString());
            return RuntimeVal(widget->windowTitle().toStdString());
        }
        if (name == "value")
        {
            if (auto *slider = qobject_cast<QAbstractSlider *>(widget))
                return RuntimeVal(BigDecimal(slider->value()));
            if (auto *progress = qobject_cast<QProgressBar *>(widget))
                return RuntimeVal(BigDecimal(progress->value()));
            if (auto *spinBox = qobject_cast<QSpinBox *>(widget))
                return RuntimeVal(BigDecimal(spinBox->value()));
            if (auto *spinBox = qobject_cast<QDoubleSpinBox *>(widget))
                return RuntimeVal(BigDecimal(QString::number(spinBox->value(), 'g', 15).toStdString()));
        }
        if (name == "minimum" || name == "maximum")
        {
            const bool minimum = name == "minimum";
            if (auto *slider = qobject_cast<QAbstractSlider *>(widget))
                return RuntimeVal(BigDecimal(minimum ? slider->minimum() : slider->maximum()));
            if (auto *progress = qobject_cast<QProgressBar *>(widget))
                return RuntimeVal(BigDecimal(minimum ? progress->minimum() : progress->maximum()));
            if (auto *spinBox = qobject_cast<QSpinBox *>(widget))
                return RuntimeVal(BigDecimal(minimum ? spinBox->minimum() : spinBox->maximum()));
            if (auto *spinBox = qobject_cast<QDoubleSpinBox *>(widget))
                return RuntimeVal(BigDecimal(QString::number(minimum ? spinBox->minimum() : spinBox->maximum(), 'g', 15).toStdString()));
        }
        if (name == "checked")
        {
            if (auto *button = qobject_cast<QAbstractButton *>(widget))
                return RuntimeVal(BigDecimal(button->isChecked() ? 1 : 0));
        }
        if (name == "currentIndex")
        {
            if (auto *comboBox = qobject_cast<QComboBox *>(widget))
                return RuntimeVal(BigDecimal(comboBox->currentIndex()));
            if (auto *tabs = qobject_cast<QTabWidget *>(widget))
                return RuntimeVal(BigDecimal(tabs->currentIndex()));
            if (auto *view = qobject_cast<QAbstractItemView *>(widget))
                return RuntimeVal(BigDecimal(view->currentIndex().row()));
        }
        if (name == "currentText")
        {
            if (auto *comboBox = qobject_cast<QComboBox *>(widget))
                return RuntimeVal(comboBox->currentText().toStdString());
            if (auto *list = qobject_cast<QListWidget *>(widget))
                return RuntimeVal(list->currentItem() ? list->currentItem()->text().toStdString() : std::string());
            if (auto *view = qobject_cast<QAbstractItemView *>(widget))
                return RuntimeVal(view->currentIndex().data().toString().toStdString());
            if (auto *fontCombo = qobject_cast<QFontComboBox *>(widget))
                return RuntimeVal(fontCombo->currentFont().family().toStdString());
        }
        if (name == "currentRow")
        {
            if (auto *list = qobject_cast<QListWidget *>(widget))
                return RuntimeVal(BigDecimal(list->currentRow()));
            if (auto *table = qobject_cast<QTableWidget *>(widget))
                return RuntimeVal(BigDecimal(table->currentRow()));
            if (auto *view = qobject_cast<QAbstractItemView *>(widget))
                return RuntimeVal(BigDecimal(view->currentIndex().row()));
        }
        if (name == "currentColumn")
        {
            if (auto *table = qobject_cast<QTableWidget *>(widget))
                return RuntimeVal(BigDecimal(table->currentColumn()));
            if (auto *view = qobject_cast<QAbstractItemView *>(widget))
                return RuntimeVal(BigDecimal(view->currentIndex().column()));
        }
        if (name == "rowCount")
        {
            if (auto *table = qobject_cast<QTableWidget *>(widget))
                return RuntimeVal(BigDecimal(table->rowCount()));
            if (auto *view = qobject_cast<QAbstractItemView *>(widget))
                return RuntimeVal(BigDecimal(view->model() ? view->model()->rowCount() : 0));
        }
        if (name == "columnCount")
        {
            if (auto *table = qobject_cast<QTableWidget *>(widget))
                return RuntimeVal(BigDecimal(table->columnCount()));
            if (auto *view = qobject_cast<QAbstractItemView *>(widget))
                return RuntimeVal(BigDecimal(view->model() ? view->model()->columnCount() : 0));
        }
        if (name == "date")
        {
            if (auto *dateEdit = qobject_cast<QDateEdit *>(widget))
                return RuntimeVal(dateEdit->date().toString(Qt::ISODate).toStdString());
        }
        if (name == "time")
        {
            if (auto *dateTimeEdit = qobject_cast<QDateTimeEdit *>(widget))
                return RuntimeVal(dateTimeEdit->time().toString(Qt::ISODateWithMs).toStdString());
        }
        if (name == "dateTime")
        {
            if (auto *dateTimeEdit = qobject_cast<QDateTimeEdit *>(widget))
                return RuntimeVal(dateTimeEdit->dateTime().toString(Qt::ISODateWithMs).toStdString());
        }
        if (name == "currentFont")
        {
            if (auto *fontCombo = qobject_cast<QFontComboBox *>(widget))
                return RuntimeVal(fontCombo->currentFont().family().toStdString());
        }
        if (name == "keySequence")
        {
            if (auto *keySequence = qobject_cast<QKeySequenceEdit *>(widget))
                return RuntimeVal(keySequence->keySequence().toString(QKeySequence::NativeText).toStdString());
        }
        if (name == "items")
        {
            Array items;
            if (auto *comboBox = qobject_cast<QComboBox *>(widget))
            {
                for (int i = 0; i < comboBox->count(); ++i)
                    items.emplace_back(comboBox->itemText(i).toStdString());
                return RuntimeVal(std::move(items));
            }
            if (auto *list = qobject_cast<QListWidget *>(widget))
            {
                for (int i = 0; i < list->count(); ++i)
                    items.emplace_back(list->item(i)->text().toStdString());
                return RuntimeVal(std::move(items));
            }
            if (auto *table = qobject_cast<QTableWidget *>(widget))
            {
                for (int row = 0; row < table->rowCount(); ++row)
                    for (int column = 0; column < table->columnCount(); ++column)
                    {
                        const auto *cell = table->item(row, column);
                        items.emplace_back(cell ? cell->text().toStdString() : std::string());
                    }
                return RuntimeVal(std::move(items));
            }
            if (auto *view = qobject_cast<QAbstractItemView *>(widget))
            {
                if (!view->model())
                    return RuntimeVal(std::move(items));
                for (int row = 0; row < view->model()->rowCount(); ++row)
                    for (int column = 0; column < view->model()->columnCount(); ++column)
                        items.emplace_back(view->model()->data(view->model()->index(row, column)).toString().toStdString());
                return RuntimeVal(std::move(items));
            }
        }
        if (name == "placeholderText")
        {
            if (auto *lineEdit = qobject_cast<QLineEdit *>(widget))
                return RuntimeVal(lineEdit->placeholderText().toStdString());
            if (auto *textEdit = qobject_cast<QTextEdit *>(widget))
                return RuntimeVal(textEdit->placeholderText().toStdString());
        }
        if (name == "readOnly")
        {
            if (auto *lineEdit = qobject_cast<QLineEdit *>(widget))
                return RuntimeVal(BigDecimal(lineEdit->isReadOnly() ? 1 : 0));
            if (auto *textEdit = qobject_cast<QTextEdit *>(widget))
                return RuntimeVal(BigDecimal(textEdit->isReadOnly() ? 1 : 0));
        }

        const QVariant value = widget->property(name.c_str());
        if (!value.isValid())
            throw std::runtime_error("unknown widget property '" + name + "'");
        if (value.metaType().id() == QMetaType::QPixmap ||
            value.metaType().id() == QMetaType::QIcon)
        {
            const QVariant source = widget->property(("_sandSource_" + name).c_str());
            if (source.isValid())
                return RuntimeVal(source.toString().toStdString());
        }
        return qt_widget_runtime_detail::fromVariant(value);
    }

    void trackDependency(QWidget *source, const std::string &property, std::function<void()> update)
    {
        if (!source)
            throw std::runtime_error("cannot track a property on a null widget");
        eventWatcher->watch(source, property, std::move(update));
    }

    void connectSignal(QWidget *widget, const std::string &signal,
                       const std::vector<std::string> &parameterTypes,
                       size_t requiredParameterCount,
                       std::function<void(const std::vector<RuntimeVal> &)> callback)
    {
        if (!widget)
            throw std::runtime_error("cannot connect a signal on a null widget");

        const size_t openParen = signal.find('(');
        const std::string signalName = signal.substr(0, openParen);
        const std::string requestedSignature = openParen == std::string::npos ? std::string() : signal;
        const QMetaObject *metaObject = widget->metaObject();
        const QMetaObject *relayMetaObject = &SandQtSignalRelay::staticMetaObject;
        QMetaMethod selectedSignal;
        QMetaMethod selectedSlot;
        size_t selectedScore = 0;
        bool selected = false;
        bool foundSignal = false;
        bool foundCompatibleSignal = false;

        for (int i = 0; i < metaObject->methodCount(); ++i)
        {
            const QMetaMethod candidate = metaObject->method(i);
            if (candidate.methodType() != QMetaMethod::Signal ||
                candidate.name().toStdString() != signalName ||
                (!requestedSignature.empty() &&
                 candidate.methodSignature().toStdString() != requestedSignature))
                continue;
            foundSignal = true;
            if (static_cast<size_t>(candidate.parameterCount()) < requiredParameterCount)
                continue;
            const size_t forwarded = std::min(parameterTypes.size(),
                                              static_cast<size_t>(candidate.parameterCount()));
            if (forwarded > 4)
                continue;

            for (int slotIndex = 0; slotIndex < relayMetaObject->methodCount(); ++slotIndex)
            {
                const QMetaMethod relayMethod = relayMetaObject->method(slotIndex);
                if (relayMethod.methodType() != QMetaMethod::Slot ||
                    static_cast<size_t>(relayMethod.parameterCount()) != forwarded)
                    continue;

                bool compatible = true;
                for (size_t parameter = 0; parameter < forwarded; ++parameter)
                {
                    const QMetaType signalType = candidate.parameterMetaType(static_cast<int>(parameter));
                    const QMetaType relayType = relayMethod.parameterMetaType(static_cast<int>(parameter));
                    if (signalType != relayType)
                    {
                        compatible = false;
                        break;
                    }
                    const std::string &expected = parameterTypes[parameter];
                    if (expected.empty() || expected == "dyna" || expected == "dynamic")
                        continue;
                    const int typeId = signalType.id();
                    const bool numberType = signalType.flags().testFlag(QMetaType::IsEnumeration) ||
                                            typeId == QMetaType::Bool || typeId == QMetaType::Int ||
                                            typeId == QMetaType::UInt || typeId == QMetaType::LongLong ||
                                            typeId == QMetaType::ULongLong || typeId == QMetaType::Float ||
                                            typeId == QMetaType::Double;
                    const bool stringType = typeId == QMetaType::QString || typeId == QMetaType::QByteArray ||
                                            typeId == QMetaType::QDate || typeId == QMetaType::QTime ||
                                            typeId == QMetaType::QDateTime ||
                                            typeId == QMetaType::QKeySequence;
                    const bool arrayType = typeId == QMetaType::QStringList || typeId == QMetaType::QVariantList ||
                                           typeId == QMetaType::QModelIndex;
                    const bool dictType = typeId == QMetaType::QFont || typeId == QMetaType::QVariantMap;
                    if ((expected == "number" || expected == "num" || expected == "bool") && !numberType)
                        compatible = false;
                    else if ((expected == "string" || expected == "str") && !stringType)
                        compatible = false;
                    else if (expected == "array" && !arrayType)
                        compatible = false;
                    else if (expected == "dict" && !dictType)
                        compatible = false;
                    if (!compatible)
                        break;
                }
                if (!compatible)
                    continue;
                foundCompatibleSignal = true;
                const size_t score = forwarded * 100 +
                                     (static_cast<size_t>(candidate.parameterCount()) == parameterTypes.size() ? 10 : 0);
                if (!selected || score > selectedScore)
                {
                    selected = true;
                    selectedScore = score;
                    selectedSignal = candidate;
                    selectedSlot = relayMethod;
                }
            }
        }

        if (!foundSignal)
            throw std::runtime_error("widget has no Qt signal '" + signal + "'");
        if (!foundCompatibleSignal || !selected)
            throw std::runtime_error("Qt signal '" + signal +
                                     "' has arguments that cannot be forwarded to the slot");

        auto *relay = new SandQtSignalRelay(std::move(callback), eventWatcher.get());
        const QMetaObject::Connection connection =
            QObject::connect(widget, selectedSignal, relay, selectedSlot, Qt::DirectConnection);
        if (!connection)
        {
            delete relay;
            throw std::runtime_error("Qt failed to connect signal '" + signal + "'");
        }
    }

    void addTabPage(QWidget *parent, QWidget *page)
    {
        if (!parent || !page || parent == page)
            return;
        if (parent->property("sandLayoutContainer").toBool())
        {
            QLayout *layout = parent->layout();
            const QString spacer = page->property("sandSpacer").toString();
            if (spacer == "horizontal" || spacer == "vertical")
            {
                layout->addItem(new QSpacerItem(
                    0, 0,
                    spacer == "horizontal" ? QSizePolicy::Expanding : QSizePolicy::Minimum,
                    spacer == "vertical" ? QSizePolicy::Expanding : QSizePolicy::Minimum));
            }
            else if (auto *form = qobject_cast<QFormLayout *>(layout))
                form->addRow(page);
            else if (auto *grid = qobject_cast<QGridLayout *>(layout))
            {
                const int row = grid->property("sandNextRow").toInt();
                grid->addWidget(page, row, 0);
                grid->setProperty("sandNextRow", row + 1);
            }
            else
                layout->addWidget(page);
        }
        else if (auto *tabs = qobject_cast<QTabWidget *>(parent))
            tabs->addTab(page, page->windowTitle());
        else if (auto *toolBox = qobject_cast<QToolBox *>(parent))
            toolBox->addItem(page, page->windowTitle());
        else if (auto *stack = qobject_cast<QStackedWidget *>(parent))
            stack->addWidget(page);
        else if (auto *splitter = qobject_cast<QSplitter *>(parent))
            splitter->addWidget(page);
        else if (auto *mdiArea = qobject_cast<QMdiArea *>(parent))
            mdiArea->addSubWindow(page);
        else if (auto *dock = qobject_cast<QDockWidget *>(parent))
        {
            if (dock->widget())
                throw std::runtime_error("DockWidget can contain only one child widget");
            dock->setWidget(page);
        }
    }

    static void applyAnchors(QWidget *widget)
    {
        if (!widget)
            return;
        QWidget *parent = widget->parentWidget();
        if (!parent)
            return;
        const int margin = widget->property("anchorMargins").isValid()
                               ? widget->property("anchorMargins").toInt()
                               : 0;
        const bool left = widget->property("anchorLeft").toBool();
        const bool right = widget->property("anchorRight").toBool();
        const bool top = widget->property("anchorTop").toBool();
        const bool bottom = widget->property("anchorBottom").toBool();
        QRect geometry = widget->geometry();
        if (left)
            geometry.setLeft(margin);
        if (right)
            geometry.setRight(parent->rect().width() - margin);
        if (top)
            geometry.setTop(margin);
        if (bottom)
            geometry.setBottom(parent->rect().height() - margin);
        widget->setGeometry(geometry);
    }

    void setProperty(QWidget *widget, const std::string &name, const RuntimeVal &value)
    {
        if (!widget)
            throw std::runtime_error("cannot set a property on a null widget");

        if (name == "anchorLeft" || name == "anchorRight" || name == "anchorTop" || name == "anchorBottom")
        {
            widget->setProperty(name.c_str(), qt_widget_runtime_detail::toBool(value, name));
            applyAnchors(widget);
        }
        else if (name == "anchorMargins")
        {
            widget->setProperty(name.c_str(), qt_widget_runtime_detail::toInt(value, name));
            applyAnchors(widget);
        }
        else if (name == "pixmap")
        {
            auto *label = qobject_cast<QLabel *>(widget);
            auto *string = value.as_str();
            if (!label || !string)
                throw std::runtime_error("widget property 'pixmap' requires Image and a file path");
            QPixmap pixmap(QString::fromStdString(string->value));
            if (pixmap.isNull())
                throw std::runtime_error("cannot load pixmap '" + string->value + "'");
            label->setPixmap(pixmap);
            widget->setProperty("_sandSource_pixmap", QString::fromStdString(string->value));
        }
        else if (name == "background")
        {
            if (auto *canvas = dynamic_cast<SandCanvasWidget *>(widget))
                canvas->setBackground(value);
            else
                throw std::runtime_error("widget property 'background' requires Canvas");
        }
        else if (name == "drawLine")
        {
            auto *canvas = dynamic_cast<SandCanvasWidget *>(widget);
            if (!canvas)
                throw std::runtime_error("widget property 'drawLine' requires Canvas");
            canvas->drawLine(value);
        }
        else if (name == "drawRect")
        {
            auto *canvas = dynamic_cast<SandCanvasWidget *>(widget);
            if (!canvas)
                throw std::runtime_error("widget property 'drawRect' requires Canvas");
            canvas->drawRect(value);
        }
        else if (name == "drawText")
        {
            auto *canvas = dynamic_cast<SandCanvasWidget *>(widget);
            if (!canvas)
                throw std::runtime_error("widget property 'drawText' requires Canvas");
            canvas->drawText(value);
        }
        else if (name == "x")
            widget->move(qt_widget_runtime_detail::toInt(value, name), widget->y());
        else if (name == "y")
            widget->move(widget->x(), qt_widget_runtime_detail::toInt(value, name));
        else if (name == "width")
            widget->resize(qt_widget_runtime_detail::toInt(value, name), widget->height());
        else if (name == "height")
            widget->resize(widget->width(), qt_widget_runtime_detail::toInt(value, name));
        else if (name == "isShow" || name == "visible")
            widget->setVisible(qt_widget_runtime_detail::toBool(value, name));
        else if (name == "enabled")
            widget->setEnabled(qt_widget_runtime_detail::toBool(value, name));
        else if (name == "text")
        {
            const auto *string = value.as_str();
            if (!string)
                throw std::runtime_error("widget property 'text' requires a string");
            const QString text = QString::fromStdString(string->value);
            if (auto *label = qobject_cast<QLabel *>(widget))
                label->setText(text);
            else if (auto *button = qobject_cast<QPushButton *>(widget))
                button->setText(text);
            else if (auto *lineEdit = qobject_cast<QLineEdit *>(widget))
                lineEdit->setText(text);
            else if (auto *textEdit = qobject_cast<QTextEdit *>(widget))
                textEdit->setPlainText(text);
            else if (auto *plainText = qobject_cast<QPlainTextEdit *>(widget))
                plainText->setPlainText(text);
            else if (auto *checkBox = qobject_cast<QCheckBox *>(widget))
                checkBox->setText(text);
            else if (auto *radioButton = qobject_cast<QRadioButton *>(widget))
                radioButton->setText(text);
            else if (auto *button = qobject_cast<QAbstractButton *>(widget))
                button->setText(text);
            else if (auto *groupBox = qobject_cast<QGroupBox *>(widget))
                groupBox->setTitle(text);
            else
                widget->setWindowTitle(text);
        }
        else if (name == "title")
        {
            const auto *string = value.as_str();
            if (!string)
                throw std::runtime_error("widget property 'title' requires a string");
            const QString title = QString::fromStdString(string->value);
            if (auto *groupBox = qobject_cast<QGroupBox *>(widget))
                groupBox->setTitle(title);
            else
                widget->setWindowTitle(title);
        }
        else if (name == "value")
        {
            if (auto *spinBox = qobject_cast<QDoubleSpinBox *>(widget))
                spinBox->setValue(qt_widget_runtime_detail::toDouble(value, name));
            else
            {
                const int number = qt_widget_runtime_detail::toInt(value, name);
                if (auto *slider = qobject_cast<QAbstractSlider *>(widget))
                    slider->setValue(number);
                else if (auto *progress = qobject_cast<QProgressBar *>(widget))
                    progress->setValue(number);
                else if (auto *spinBox = qobject_cast<QSpinBox *>(widget))
                    spinBox->setValue(number);
                else
                    throw std::runtime_error("widget property 'value' requires Slider, ProgressBar, or a spin box");
            }
        }
        else if (name == "minimum" || name == "maximum")
        {
            const bool minimum = name == "minimum";
            if (auto *spinBox = qobject_cast<QDoubleSpinBox *>(widget))
            {
                const double converted = qt_widget_runtime_detail::toDouble(value, name);
                if (minimum)
                    spinBox->setMinimum(converted);
                else
                    spinBox->setMaximum(converted);
            }
            else
            {
                const int number = qt_widget_runtime_detail::toInt(value, name);
                if (auto *slider = qobject_cast<QAbstractSlider *>(widget))
                {
                    if (minimum)
                        slider->setMinimum(number);
                    else
                        slider->setMaximum(number);
                }
                else if (auto *progress = qobject_cast<QProgressBar *>(widget))
                {
                    if (minimum)
                        progress->setMinimum(number);
                    else
                        progress->setMaximum(number);
                }
                else if (auto *spinBox = qobject_cast<QSpinBox *>(widget))
                {
                    if (minimum)
                        spinBox->setMinimum(number);
                    else
                        spinBox->setMaximum(number);
                }
                else
                    throw std::runtime_error("widget property '" + name + "' requires Slider, ProgressBar, or a spin box");
            }
        }
        else if (name == "checked")
        {
            auto *button = qobject_cast<QAbstractButton *>(widget);
            if (!button)
                throw std::runtime_error("widget property 'checked' requires Button, CheckBox, or RadioButton");
            if (qobject_cast<QPushButton *>(button))
                button->setCheckable(true);
            button->setChecked(qt_widget_runtime_detail::toBool(value, name));
        }
        else if (name == "currentIndex")
        {
            auto *comboBox = qobject_cast<QComboBox *>(widget);
            const int index = qt_widget_runtime_detail::toInt(value, name);
            if (comboBox)
                comboBox->setCurrentIndex(index);
            else if (auto *tabs = qobject_cast<QTabWidget *>(widget))
                tabs->setCurrentIndex(index);
            else if (auto *view = qobject_cast<QAbstractItemView *>(widget))
            {
                if (!view->model())
                    throw std::runtime_error("widget property 'currentIndex' requires an item view model");
                view->setCurrentIndex(view->model()->index(index, 0));
            }
            else
                throw std::runtime_error("widget property 'currentIndex' requires a combo box, tab, or item view");
        }
        else if (name == "placeholderText")
        {
            const auto *string = value.as_str();
            if (!string)
                throw std::runtime_error("widget property 'placeholderText' requires a string");
            const QString text = QString::fromStdString(string->value);
            if (auto *lineEdit = qobject_cast<QLineEdit *>(widget))
                lineEdit->setPlaceholderText(text);
            else if (auto *textEdit = qobject_cast<QTextEdit *>(widget))
                textEdit->setPlaceholderText(text);
            else
                throw std::runtime_error("widget property 'placeholderText' requires TextBox or TextArea");
        }
        else if (name == "readOnly")
        {
            const bool readOnly = qt_widget_runtime_detail::toBool(value, name);
            if (auto *lineEdit = qobject_cast<QLineEdit *>(widget))
                lineEdit->setReadOnly(readOnly);
            else if (auto *textEdit = qobject_cast<QTextEdit *>(widget))
                textEdit->setReadOnly(readOnly);
            else
                throw std::runtime_error("widget property 'readOnly' requires TextBox or TextArea");
        }
        else if (name == "orientation")
        {
            const auto *string = value.as_str();
            auto *slider = qobject_cast<QAbstractSlider *>(widget);
            if (!slider || !string)
                throw std::runtime_error("widget property 'orientation' requires a slider or scroll bar and a string");
            if (string->value == "horizontal")
                slider->setOrientation(Qt::Horizontal);
            else if (string->value == "vertical")
                slider->setOrientation(Qt::Vertical);
            else
                throw std::runtime_error("widget orientation must be 'horizontal' or 'vertical'");
        }
        else if (name == "items")
        {
            QStringList items;
            if (const auto *array = value.as_array())
            {
                for (const auto &item : array->value)
                {
                    const auto *text = item.as_str();
                    if (!text)
                        throw std::runtime_error("widget property 'items' requires strings");
                    items.push_back(QString::fromStdString(text->value));
                }
            }
            else if (const auto *string = value.as_str())
            {
                std::istringstream input(string->value);
                std::string item;
                while (std::getline(input, item, ','))
                    items.push_back(QString::fromStdString(item));
            }
            else
                throw std::runtime_error("widget property 'items' requires a string or array of strings");

            if (auto *comboBox = qobject_cast<QComboBox *>(widget))
            {
                comboBox->clear();
                comboBox->addItems(items);
            }
            else if (auto *list = qobject_cast<QListWidget *>(widget))
            {
                list->clear();
                list->addItems(items);
            }
            else if (auto *view = qobject_cast<QAbstractItemView *>(widget);
                     view && !qobject_cast<QTableWidget *>(widget))
            {
                auto *model = qobject_cast<QStandardItemModel *>(view->model());
                if (!model)
                    throw std::runtime_error("widget property 'items' requires a standard item model");
                if (model->columnCount() == 0)
                    model->setColumnCount(1);
                model->removeRows(0, model->rowCount());
                const int columns = model->columnCount();
                model->setRowCount(static_cast<int>((items.size() + columns - 1) / columns));
                for (qsizetype i = 0; i < items.size(); ++i)
                    model->setItem(static_cast<int>(i / columns), static_cast<int>(i % columns),
                                   new QStandardItem(items[i]));
            }
            else if (auto *table = qobject_cast<QTableWidget *>(widget))
            {
                if (table->columnCount() == 0)
                    table->setColumnCount(1);
                table->clearContents();
                table->setRowCount(static_cast<int>((items.size() + table->columnCount() - 1) / table->columnCount()));
                for (qsizetype i = 0; i < items.size(); ++i)
                    table->setItem(static_cast<int>(i / table->columnCount()),
                                   static_cast<int>(i % table->columnCount()),
                                   new QTableWidgetItem(items[i]));
            }
            else
                throw std::runtime_error("widget property 'items' requires a list or table view");
        }
        else if (name == "currentRow")
        {
            const int row = qt_widget_runtime_detail::toInt(value, name);
            if (auto *list = qobject_cast<QListWidget *>(widget))
                list->setCurrentRow(row);
            else if (auto *table = qobject_cast<QTableWidget *>(widget))
                table->setCurrentCell(row, std::max(0, table->currentColumn()));
            else if (auto *view = qobject_cast<QAbstractItemView *>(widget))
            {
                if (!view->model())
                    throw std::runtime_error("widget property 'currentRow' requires an item view model");
                view->setCurrentIndex(view->model()->index(row, std::max(0, view->currentIndex().column())));
            }
            else
                throw std::runtime_error("widget property 'currentRow' requires an item view");
        }
        else if (name == "currentColumn")
        {
            auto *table = qobject_cast<QTableWidget *>(widget);
            const int column = qt_widget_runtime_detail::toInt(value, name);
            if (table)
                table->setCurrentCell(std::max(0, table->currentRow()), column);
            else if (auto *view = qobject_cast<QAbstractItemView *>(widget))
            {
                if (!view->model())
                    throw std::runtime_error("widget property 'currentColumn' requires an item view model");
                view->setCurrentIndex(view->model()->index(std::max(0, view->currentIndex().row()), column));
            }
            else
                throw std::runtime_error("widget property 'currentColumn' requires a table view");
        }
        else if (name == "rowCount" || name == "columnCount")
        {
            auto *table = qobject_cast<QTableWidget *>(widget);
            const int count = qt_widget_runtime_detail::toInt(value, name);
            if (count < 0)
                throw std::runtime_error("widget property '" + name + "' cannot be negative");
            if (table)
            {
                if (name == "rowCount")
                    table->setRowCount(count);
                else
                    table->setColumnCount(count);
            }
            else if (auto *view = qobject_cast<QAbstractItemView *>(widget))
            {
                QStandardItemModel *model = qobject_cast<QStandardItemModel *>(view->model());
                if (!model)
                    throw std::runtime_error("widget property '" + name + "' requires an item view model");
                if (name == "rowCount")
                    model->setRowCount(count);
                else
                    model->setColumnCount(count);
            }
            else
                throw std::runtime_error("widget property '" + name + "' requires a table or item view");
        }
        else if (name == "date")
        {
            auto *dateEdit = qobject_cast<QDateEdit *>(widget);
            const auto *string = value.as_str();
            if (!dateEdit || !string)
                throw std::runtime_error("widget property 'date' requires DateEdit and a string");
            const QDate date = QDate::fromString(QString::fromStdString(string->value), Qt::ISODate);
            if (!date.isValid())
                throw std::runtime_error("widget property 'date' must use YYYY-MM-DD format");
            dateEdit->setDate(date);
        }
        else if (name == "time")
        {
            auto *dateTimeEdit = qobject_cast<QDateTimeEdit *>(widget);
            const auto *string = value.as_str();
            if (!dateTimeEdit || !string)
                throw std::runtime_error("widget property 'time' requires TimeEdit or DateTimeEdit and a string");
            const QTime time = QTime::fromString(QString::fromStdString(string->value), Qt::ISODateWithMs);
            if (!time.isValid())
                throw std::runtime_error("widget property 'time' must use HH:mm:ss[.zzz] format");
            dateTimeEdit->setTime(time);
        }
        else if (name == "dateTime")
        {
            auto *dateTimeEdit = qobject_cast<QDateTimeEdit *>(widget);
            const auto *string = value.as_str();
            if (!dateTimeEdit || !string)
                throw std::runtime_error("widget property 'dateTime' requires DateTimeEdit and a string");
            const QDateTime dateTime = QDateTime::fromString(QString::fromStdString(string->value), Qt::ISODateWithMs);
            if (!dateTime.isValid())
                throw std::runtime_error("widget property 'dateTime' must use ISO 8601 format");
            dateTimeEdit->setDateTime(dateTime);
        }
        else if (name == "currentFont" || name == "currentText")
        {
            auto *fontCombo = qobject_cast<QFontComboBox *>(widget);
            const auto *string = value.as_str();
            if (!fontCombo || !string)
                throw std::runtime_error("widget property '" + name + "' requires FontComboBox and a string");
            QFont font = fontCombo->currentFont();
            font.setFamily(QString::fromStdString(string->value));
            fontCombo->setCurrentFont(font);
        }
        else if (name == "keySequence")
        {
            auto *keySequenceEdit = qobject_cast<QKeySequenceEdit *>(widget);
            const auto *string = value.as_str();
            if (!keySequenceEdit || !string)
                throw std::runtime_error("widget property 'keySequence' requires KeySequenceEdit and a string");
            keySequenceEdit->setKeySequence(QKeySequence::fromString(QString::fromStdString(string->value),
                                                                      QKeySequence::PortableText));
        }
        else if (name == "buttons")
        {
            auto *buttonBox = qobject_cast<QDialogButtonBox *>(widget);
            if (!buttonBox)
                throw std::runtime_error("widget property 'buttons' requires DialogButtonBox");

            QStringList names;
            if (const auto *array = value.as_array())
            {
                for (const auto &item : array->value)
                {
                    const auto *text = item.as_str();
                    if (!text)
                        throw std::runtime_error("widget property 'buttons' requires strings");
                    names.push_back(QString::fromStdString(text->value));
                }
            }
            else if (const auto *string = value.as_str())
                names = QString::fromStdString(string->value).split(',');
            else
                throw std::runtime_error("widget property 'buttons' requires a string or array of strings");

            QDialogButtonBox::StandardButtons buttons;
            for (const QString &name : names)
            {
                const QString normalized = name.trimmed().toLower();
                if (normalized == "ok")
                    buttons |= QDialogButtonBox::Ok;
                else if (normalized == "cancel")
                    buttons |= QDialogButtonBox::Cancel;
                else if (normalized == "yes")
                    buttons |= QDialogButtonBox::Yes;
                else if (normalized == "no")
                    buttons |= QDialogButtonBox::No;
                else if (normalized == "save")
                    buttons |= QDialogButtonBox::Save;
                else if (normalized == "open")
                    buttons |= QDialogButtonBox::Open;
                else if (normalized == "apply")
                    buttons |= QDialogButtonBox::Apply;
                else if (normalized == "close")
                    buttons |= QDialogButtonBox::Close;
                else if (normalized == "reset")
                    buttons |= QDialogButtonBox::Reset;
                else if (normalized == "help")
                    buttons |= QDialogButtonBox::Help;
                else
                    throw std::runtime_error("unsupported DialogButtonBox button '" + name.toStdString() + "'");
            }
            buttonBox->setStandardButtons(buttons);
        }
        else
        {
            const QByteArray propertyName = QByteArray::fromStdString(name);
            const int propertyIndex = widget->metaObject()->indexOfProperty(propertyName.constData());
            if (propertyIndex >= 0)
            {
                const QMetaProperty property = widget->metaObject()->property(propertyIndex);
                if (!property.isWritable())
                    throw std::runtime_error("Qt widget property '" + name + "' is read-only");
                const QVariant converted = qt_widget_runtime_detail::convertToMetaType(
                    value, property.metaType(), widget->metaObject(), property.enumerator());
                if (!property.write(widget, converted))
                    throw std::runtime_error("Qt rejected value for widget property '" + name + "'");
                if (value.as_str() &&
                    (property.metaType().id() == QMetaType::QPixmap ||
                     property.metaType().id() == QMetaType::QIcon))
                    widget->setProperty(("_sandSource_" + name).c_str(),
                                        QString::fromStdString(value.as_str()->value));
            }
            else
            {
                widget->setProperty(name.c_str(), qt_widget_runtime_detail::toVariant(value));
            }
        }
    }

    void show(QWidget *widget)
    {
        if (!widget)
            throw std::runtime_error("cannot show a null widget");
        widget->show();
    }

    RuntimeVal messageBox(const std::string &title, const std::string &text)
    {
        qt_widget_runtime_detail::ensureApplication();
        QMessageBox::information(nullptr, QString::fromStdString(title), QString::fromStdString(text));
        return RuntimeVal();
    }

    bool confirmDialog(const std::string &title, const std::string &text)
    {
        qt_widget_runtime_detail::ensureApplication();
        return QMessageBox::question(nullptr, QString::fromStdString(title), QString::fromStdString(text),
                                     QMessageBox::Yes | QMessageBox::No) == QMessageBox::Yes;
    }

    std::string openFileDialog(const std::string &title)
    {
        qt_widget_runtime_detail::ensureApplication();
        return QFileDialog::getOpenFileName(nullptr, QString::fromStdString(title)).toStdString();
    }

    std::string saveFileDialog(const std::string &title)
    {
        qt_widget_runtime_detail::ensureApplication();
        return QFileDialog::getSaveFileName(nullptr, QString::fromStdString(title)).toStdString();
    }

    std::string inputDialog(const std::string &title, const std::string &prompt)
    {
        qt_widget_runtime_detail::ensureApplication();
        bool ok = false;
        QString value = QInputDialog::getText(nullptr, QString::fromStdString(title),
                                              QString::fromStdString(prompt), QLineEdit::Normal, QString(), &ok);
        return ok ? value.toStdString() : std::string();
    }

    int runEventLoop()
    {
        auto *application = qobject_cast<QApplication *>(QCoreApplication::instance());
        if (!application)
            return 0;

        for (const auto &widget : rootWidgets)
        {
            if (widget && widget->isVisible())
                return application->exec();
        }
        if (!timers.empty())
        {
            const auto started = std::chrono::steady_clock::now();
            while (std::chrono::steady_clock::now() - started < std::chrono::seconds(30))
            {
                application->processEvents(QEventLoop::AllEvents, 10);
                bool active = false;
                for (const auto &timer : timers)
                    active = active || timer.second->isActive();
                if (!active)
                    break;
            }
        }
        return 0;
    }

private:
    class EventWatcher : public QObject
    {
    public:
        void watch(QWidget *widget, const std::string &property, std::function<void()> update)
        {
            widget->installEventFilter(this);
            callbacks[widget][property].push_back(std::move(update));
            if (!connectedWidgets.insert(widget).second)
                return;
            if (auto *slider = qobject_cast<QAbstractSlider *>(widget))
                QObject::connect(slider, &QAbstractSlider::valueChanged, this, [this, widget](int) { notify(widget, {"value"}); });
            else if (auto *progress = qobject_cast<QProgressBar *>(widget))
                QObject::connect(progress, &QProgressBar::valueChanged, this, [this, widget](int) { notify(widget, {"value"}); });
            else if (auto *spinBox = qobject_cast<QSpinBox *>(widget))
                QObject::connect(spinBox, qOverload<int>(&QSpinBox::valueChanged), this, [this, widget](int) { notify(widget, {"value"}); });
            else if (auto *spinBox = qobject_cast<QDoubleSpinBox *>(widget))
                QObject::connect(spinBox, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this, widget](double) { notify(widget, {"value"}); });
            else if (auto *comboBox = qobject_cast<QComboBox *>(widget))
                QObject::connect(comboBox, qOverload<int>(&QComboBox::currentIndexChanged), this, [this, widget](int) { notify(widget, {"currentIndex", "currentText"}); });
            else if (auto *button = qobject_cast<QAbstractButton *>(widget))
                QObject::connect(button, &QAbstractButton::toggled, this, [this, widget](bool) { notify(widget, {"checked"}); });
            else if (auto *lineEdit = qobject_cast<QLineEdit *>(widget))
                QObject::connect(lineEdit, &QLineEdit::textChanged, this, [this, widget](const QString &) { notify(widget, {"text"}); });
            else if (auto *textEdit = qobject_cast<QTextEdit *>(widget))
                QObject::connect(textEdit, &QTextEdit::textChanged, this, [this, widget]() { notify(widget, {"text"}); });
            else if (auto *list = qobject_cast<QListWidget *>(widget))
                QObject::connect(list, &QListWidget::currentRowChanged, this, [this, widget](int) { notify(widget, {"currentRow", "currentText"}); });
            else if (auto *table = qobject_cast<QTableWidget *>(widget))
                QObject::connect(table, &QTableWidget::currentCellChanged, this, [this, widget](int, int, int, int) { notify(widget, {"currentRow", "currentColumn"}); });
            else if (auto *view = qobject_cast<QAbstractItemView *>(widget))
            {
                if (view->selectionModel())
                    QObject::connect(view->selectionModel(), &QItemSelectionModel::currentChanged, this,
                                     [this, widget](const QModelIndex &, const QModelIndex &) {
                                         notify(widget, {"currentRow", "currentColumn", "currentText"});
                                     });
            }
            else if (auto *dateTimeEdit = qobject_cast<QDateTimeEdit *>(widget))
            {
                QObject::connect(dateTimeEdit, &QDateTimeEdit::dateChanged, this,
                                 [this, widget](const QDate &) { notify(widget, {"date"}); });
                QObject::connect(dateTimeEdit, &QDateTimeEdit::timeChanged, this,
                                 [this, widget](const QTime &) { notify(widget, {"time"}); });
                QObject::connect(dateTimeEdit, &QDateTimeEdit::dateTimeChanged, this,
                                 [this, widget](const QDateTime &) { notify(widget, {"dateTime"}); });
            }
            else if (auto *tabs = qobject_cast<QTabWidget *>(widget))
                QObject::connect(tabs, &QTabWidget::currentChanged, this, [this, widget](int) { notify(widget, {"currentIndex"}); });
        }

    protected:
        bool eventFilter(QObject *watched, QEvent *event) override
        {
            auto *widget = qobject_cast<QWidget *>(watched);
            if (!widget)
                return QObject::eventFilter(watched, event);
            if (dispatchingWidgets.find(widget) != dispatchingWidgets.end())
                return QObject::eventFilter(watched, event);

            std::vector<std::string> changedProperties;
            switch (event->type())
            {
            case QEvent::Resize:
                changedProperties = {"width", "weith", "height"};
                break;
            case QEvent::Move:
                changedProperties = {"x", "y"};
                break;
            case QEvent::Show:
            case QEvent::Hide:
                changedProperties = {"isShow", "visible"};
                break;
            case QEvent::DynamicPropertyChange:
                changedProperties.push_back(
                    static_cast<QDynamicPropertyChangeEvent *>(event)->propertyName().toStdString());
                break;
            default:
                break;
            }

            notify(widget, changedProperties);
            return QObject::eventFilter(watched, event);
        }

    private:
        void notify(QWidget *widget, const std::vector<std::string> &changedProperties)
        {
            auto widgetIt = callbacks.find(widget);
            if (widgetIt == callbacks.end() || dispatchingWidgets.find(widget) != dispatchingWidgets.end())
                return;
            {
                std::vector<std::function<void()>> updates;
                for (const auto &property : changedProperties)
                {
                    auto propertyIt = widgetIt->second.find(property);
                    if (propertyIt != widgetIt->second.end())
                        updates.insert(updates.end(), propertyIt->second.begin(), propertyIt->second.end());
                }
                dispatchingWidgets.insert(widget);
                for (const auto &update : updates)
                {
                    try
                    {
                        update();
                    }
                    catch (const std::exception &error)
                    {
                        
                    }
                }
                dispatchingWidgets.erase(widget);
            }
        }

        std::unordered_map<QWidget *, std::unordered_map<std::string, std::vector<std::function<void()>>>> callbacks;
        std::unordered_set<QWidget *> dispatchingWidgets;
        std::unordered_set<QWidget *> connectedWidgets;
    };

    std::vector<QPointer<QWidget>> rootWidgets;
    std::unique_ptr<EventWatcher> eventWatcher;
    std::unordered_map<int, std::shared_ptr<QTimer>> timers;
    int nextTimerId = 1;
};
#endif