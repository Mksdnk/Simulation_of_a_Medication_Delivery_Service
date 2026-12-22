#include "warehouse3dview.h"

#include <QJsonArray>
#include <QHash>
#include <QKeyEvent>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

namespace {

struct Point3 {
    double x = 0;
    double y = 0;
    double z = 0;
};

struct Projected {
    QPointF pixel;
    double depth = 0;
};

struct Face {
    QPolygonF polygon;
    QColor color;
    double depth = 0;
};

Projected project(Point3 point, const QSize &size, double yaw,
                  double pitch, double zoom)
{
    const double x = point.x * std::cos(yaw) + point.z * std::sin(yaw);
    const double z = -point.x * std::sin(yaw) + point.z * std::cos(yaw);
    const double y = point.y * std::cos(pitch) - z * std::sin(pitch);
    const double depth = point.y * std::sin(pitch) + z * std::cos(pitch);
    const double perspective = zoom * 54.0 / std::max(0.58, 1.0 + depth / 34.0);
    return {QPointF(size.width() * 0.5 + x * perspective,
                    size.height() * 0.61 - y * perspective), depth};
}

QColor shaded(QColor color, double factor)
{
    return QColor(std::clamp(static_cast<int>(color.red() * factor), 0, 255),
                  std::clamp(static_cast<int>(color.green() * factor), 0, 255),
                  std::clamp(static_cast<int>(color.blue() * factor), 0, 255));
}

void addCuboid(QVector<Face> *faces, Point3 center, Point3 size, QColor color,
               const QSize &canvas, double yaw, double pitch, double zoom)
{
    const double hx = size.x / 2.0, hy = size.y / 2.0, hz = size.z / 2.0;
    const Point3 vertex[] = {
        {center.x - hx, center.y - hy, center.z - hz},
        {center.x + hx, center.y - hy, center.z - hz},
        {center.x + hx, center.y + hy, center.z - hz},
        {center.x - hx, center.y + hy, center.z - hz},
        {center.x - hx, center.y - hy, center.z + hz},
        {center.x + hx, center.y - hy, center.z + hz},
        {center.x + hx, center.y + hy, center.z + hz},
        {center.x - hx, center.y + hy, center.z + hz}
    };
    const int indices[6][4] = {
        {0,1,2,3}, {4,5,6,7}, {0,4,7,3},
        {1,5,6,2}, {3,2,6,7}, {0,1,5,4}
    };
    const double lighting[] = {0.72, 0.93, 0.78, 0.65, 1.22, 0.52};
    for (int face = 0; face < 6; ++face) {
        Face item;
        item.color = shaded(color, lighting[face]);
        for (int corner = 0; corner < 4; ++corner) {
            const Projected p = project(vertex[indices[face][corner]],
                                        canvas, yaw, pitch, zoom);
            item.polygon << p.pixel;
            item.depth += p.depth / 4.0;
        }
        faces->append(item);
    }
}

QColor medicineColor(int index)
{
    static const QColor colors[] = {
        QColor("#44b6b1"), QColor("#8a96eb"), QColor("#df996b"),
        QColor("#db749a"), QColor("#7cae68"), QColor("#e6b453")
    };
    return colors[index % 6];
}

} // namespace

Warehouse3DView::Warehouse3DView(QWidget *parent) : QWidget(parent)
{
    setMinimumSize(650, 450);
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setToolTip(QStringLiteral("ЛКМ: вращение / выбор · Колесо: масштаб · Двойной щелчок: сброс"));
    timer_.setInterval(45);
    connect(&timer_, &QTimer::timeout, this, [this] {
        if (!isVisible()) return;
        animation_ += 0.035;
        update();
    });
    timer_.start();
}

void Warehouse3DView::setSimulationState(const QJsonObject &state)
{
    state_ = state;
    const int count = state_.value(QStringLiteral("days")).toArray().size();
    day_ = count;
    selected_.clear();
    update();
}

void Warehouse3DView::setDay(int day)
{
    day_ = std::clamp(day, 0,
        static_cast<int>(state_.value(QStringLiteral("days")).toArray().size()));
    update();
}

void Warehouse3DView::setRacksVisible(bool value) { racksVisible_ = value; update(); }
void Warehouse3DView::setCouriersVisible(bool value) { couriersVisible_ = value; update(); }
void Warehouse3DView::setTransportVisible(bool value) { transportVisible_ = value; update(); }
void Warehouse3DView::setRoutesVisible(bool value) { routesVisible_ = value; update(); }

void Warehouse3DView::resetCamera()
{
    yaw_ = 0.56;
    pitch_ = 0.49;
    zoom_ = 1.0;
    update();
}

void Warehouse3DView::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    QLinearGradient sky(0, 0, 0, height());
    sky.setColorAt(0, QColor("#d9edf5"));
    sky.setColorAt(0.64, QColor("#f4f8fb"));
    sky.setColorAt(1, QColor("#eef3ed"));
    painter.fillRect(rect(), sky);
    hotspots_.clear();
    const auto p = [this](Point3 point) {
        return project(point, size(), yaw_, pitch_, zoom_).pixel;
    };
    painter.setPen(QPen(QColor("#bdd3ca"), 1));
    for (int z = -8; z <= 9; ++z)
        painter.drawLine(p({-10.5, 0, static_cast<double>(z)}),
                         p({10.5, 0, static_cast<double>(z)}));
    for (int x = -10; x <= 10; ++x)
        painter.drawLine(p({static_cast<double>(x), 0, -8.5}),
                         p({static_cast<double>(x), 0, 9.5}));

    const QJsonArray medicines = state_.value(QStringLiteral("medicines")).toArray();
    QJsonArray stock = state_.value(QStringLiteral("currentStock")).toArray();
    const QJsonArray days = state_.value(QStringLiteral("days")).toArray();
    QJsonObject day;
    if (day_ > 0 && day_ <= days.size()) {
        day = days[day_ - 1].toObject();
        stock = day.value(QStringLiteral("stock")).toArray();
    }
    QHash<int, int> available;
    for (const QJsonValue &entry : stock) {
        const QJsonObject item = entry.toObject();
        available.insert(item.value(QStringLiteral("medicineId")).toInt(),
                         item.value(QStringLiteral("quantity")).toInt());
    }
    QVector<Face> faces;
    faces.reserve(1400);
    addCuboid(&faces, {0, -0.18, 0}, {20, 0.3, 17}, QColor("#d8e3e3"),
              size(), yaw_, pitch_, zoom_);

    if (racksVisible_) {
        // Four rows of steel shelving. Medicine boxes reflect their stock.
        for (int rack = 0; rack < 4; ++rack) {
            const double z = -5.7 + rack * 3.6;
            for (int end : {-1, 1}) {
                const double x = end * 7.8;
                addCuboid(&faces, {x, 1.4, z}, {0.17, 2.8, 2.8}, QColor("#617c90"),
                          size(), yaw_, pitch_, zoom_);
            }
            for (int tier = 0; tier < 3; ++tier) {
                const double height = 0.17 + tier * 1.15;
                addCuboid(&faces, {0, height, z}, {15.7, 0.16, 2.95},
                          QColor("#96abb9"), size(), yaw_, pitch_, zoom_);
            }
        }
        for (int i = 0; i < medicines.size(); ++i) {
            const QJsonObject medicine = medicines[i].toObject();
            const int id = medicine.value(QStringLiteral("id")).toInt();
            const int quantity = available.value(id);
            const int rack = i % 4;
            const int column = (i / 4) % 5;
            const int tier = (i / 7) % 3;
            const double x = -5.9 + column * 2.9;
            const double y = 0.56 + tier * 1.15;
            const double z = -5.7 + rack * 3.6;
            // 1–3 drawn parcels are schematic quantities, not individual units.
            const int displayed = quantity <= 0 ? 0 : std::min(3, 1 + quantity / 120);
            for (int box = 0; box < displayed; ++box) {
                const double boxX = x + box * 0.43;
                addCuboid(&faces, {boxX, y, z}, {0.68, 0.67, 1.15},
                          medicineColor(i), size(), yaw_, pitch_, zoom_);
                // Raised white medical cross on each cardboard package.
                addCuboid(&faces, {boxX, y, z + 0.594}, {0.33, 0.095, 0.045},
                          QColor("#f8fafc"), size(), yaw_, pitch_, zoom_);
                addCuboid(&faces, {boxX, y, z + 0.594}, {0.095, 0.33, 0.045},
                          QColor("#f8fafc"), size(), yaw_, pitch_, zoom_);
            }
            hotspots_.append({p({x + 0.4, y + 0.45, z}),
                QStringLiteral("Лекарство: %1 (%2)\nID: %3\nОстаток: %4 упаковок")
                    .arg(medicine.value(QStringLiteral("name")).toString(),
                         medicine.value(QStringLiteral("dosage")).toString())
                    .arg(id).arg(quantity)});
        }
    }

    if (routesVisible_) {
        painter.setPen(QPen(QColor("#18a7a0"), 3, Qt::DashLine,
                            Qt::RoundCap, Qt::RoundJoin));
        QPainterPath path(p({-8, 0.04, 7.6}));
        path.lineTo(p({-2, 0.04, 7.6}));
        path.lineTo(p({2, 0.04, 5.3}));
        path.lineTo(p({9.2, 0.04, 5.3}));
        painter.drawPath(path);
    }

    int couriers = state_.value(QStringLiteral("settings")).toObject()
                       .value(QStringLiteral("couriers")).toInt(3);
    const QJsonArray loads = day.value(QStringLiteral("courierLoads")).toArray();
    if (couriersVisible_) {
        for (int i = 0; i < couriers; ++i) {
            const double walking = std::sin(animation_ + i * 1.2) * 0.23;
            const double x = -7.2 + i * (15.0 / std::max(1, couriers - 1));
            const double z = 7.1 + 0.20 * std::cos(animation_ * 0.6 + i);
            const QColor jacket = medicineColor(i + 2);
            // Each courier is a 3D character made from torso, head, arms, legs and bag.
            addCuboid(&faces, {x, 1.34, z}, {0.65, 0.88, 0.44}, jacket,
                      size(), yaw_, pitch_, zoom_);
            addCuboid(&faces, {x, 1.52, z + 0.24}, {0.53, 0.15, 0.06},
                      QColor("#f8e07d"), size(), yaw_, pitch_, zoom_);
            addCuboid(&faces, {x, 2.04, z}, {0.52, 0.48, 0.48}, QColor("#e3ad83"),
                      size(), yaw_, pitch_, zoom_);
            addCuboid(&faces, {x, 2.30, z}, {0.57, 0.14, 0.56},
                      QColor("#203c53"), size(), yaw_, pitch_, zoom_);
            addCuboid(&faces, {x - 0.46, 1.30, z}, {0.23, 0.73, 0.32}, jacket,
                      size(), yaw_, pitch_, zoom_);
            addCuboid(&faces, {x + 0.46, 1.30, z}, {0.23, 0.73, 0.32}, jacket,
                      size(), yaw_, pitch_, zoom_);
            addCuboid(&faces, {x - 0.19, 0.45, z + walking}, {0.23, 0.8, 0.27},
                      QColor("#344054"), size(), yaw_, pitch_, zoom_);
            addCuboid(&faces, {x + 0.19, 0.45, z - walking}, {0.23, 0.8, 0.27},
                      QColor("#344054"), size(), yaw_, pitch_, zoom_);
            addCuboid(&faces, {x, 1.33, z - 0.45}, {0.56, 0.78, 0.30},
                      QColor("#e3a44b"), size(), yaw_, pitch_, zoom_);
            const int courierLoad = i < loads.size() ? loads[i].toInt() : 0;
            hotspots_.append({p({x, 2.23, z}), QStringLiteral("Курьер №%1\nДоставок за день: %2")
                                      .arg(i + 1).arg(courierLoad)});
        }
    }

    if (transportVisible_) {
        const double vanX = 7.0 + std::sin(animation_ * 0.22) * 1.1;
        const double vanZ = -8.1;
        addCuboid(&faces, {vanX - 0.85, 1.15, vanZ}, {3.2, 2.1, 1.8},
                  QColor("#f2f8f9"), size(), yaw_, pitch_, zoom_);
        addCuboid(&faces, {vanX + 1.25, 0.95, vanZ}, {1.25, 1.65, 1.8},
                  QColor("#0f9c98"), size(), yaw_, pitch_, zoom_);
        addCuboid(&faces, {vanX + 1.35, 1.42, vanZ + 0.91}, {0.74, 0.58, 0.08},
                  QColor("#a5d8e8"), size(), yaw_, pitch_, zoom_);
        addCuboid(&faces, {vanX - 0.75, 1.35, vanZ + 0.93}, {0.68, 0.19, 0.08},
                  QColor("#0f9c98"), size(), yaw_, pitch_, zoom_);
        addCuboid(&faces, {vanX - 0.75, 1.35, vanZ + 0.93}, {0.19, 0.68, 0.08},
                  QColor("#0f9c98"), size(), yaw_, pitch_, zoom_);
        for (double xOff : {-1.55, 1.12}) {
            for (double zOff : {-0.87, 0.87})
                addCuboid(&faces, {vanX + xOff, 0.43, vanZ + zOff},
                          {0.67, 0.77, 0.31}, QColor("#24303f"),
                          size(), yaw_, pitch_, zoom_);
        }
        hotspots_.append({p({vanX, 2.3, vanZ}),
                          QStringLiteral("Фургон доставки\nПеревозит партии от поставщиков")});
    }

    const QJsonArray damaged = day.value(QStringLiteral("damaged")).toArray();
    for (int i = 0; i < std::min(5, static_cast<int>(damaged.size())); ++i) {
        const double x = -7.5 + i * 1.25;
        const QJsonObject loss = damaged[i].toObject();
        addCuboid(&faces, {x, 0.55, -8.0}, {0.9, 1.0, 0.9},
                  QColor("#d95454"), size(), yaw_, pitch_, zoom_);
        hotspots_.append({p({x, 1.1, -8.0}),
            QStringLiteral("Повреждённая партия\nЛекарство ID %1\nСписано %2 шт.")
                .arg(loss.value(QStringLiteral("medicineId")).toInt())
                .arg(loss.value(QStringLiteral("quantity")).toInt())});
    }

    std::sort(faces.begin(), faces.end(), [](const Face &a, const Face &b) {
        return a.depth > b.depth;
    });
    for (const Face &face : faces) {
        painter.setBrush(face.color);
        painter.setPen(QPen(shaded(face.color, 0.68), 0.65));
        painter.drawPolygon(face.polygon);
    }

    // The overlay stays readable independently of camera rotation.
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(17, 48, 65, 228));
    painter.drawRoundedRect(QRectF(16, 14, 340, 76), 12, 12);
    painter.setPen(Qt::white);
    QFont large = painter.font(); large.setBold(true); large.setPointSize(13);
    painter.setFont(large);
    painter.drawText(QRectF(30, 23, 320, 25), Qt::AlignLeft,
                     QStringLiteral("СКЛАД / ДЕНЬ %1").arg(day_));
    QFont small = painter.font(); small.setBold(false); small.setPointSize(10);
    painter.setFont(small);
    painter.drawText(QRectF(30, 50, 320, 29), Qt::AlignLeft,
                     QStringLiteral("%1 препаратов · %2 курьеров · 3D-просмотр")
                         .arg(medicines.size()).arg(couriers));
    const int incidents = day.value(QStringLiteral("courierIncidents")).toInt();
    int delays = 0;
    for (const QJsonValue &value : day.value(QStringLiteral("newSupplyRequests")).toArray())
        if (value.toObject().value(QStringLiteral("delayed")).toBool()) ++delays;
    if (incidents > 0 || !damaged.isEmpty() || delays > 0) {
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(177, 64, 64, 229));
        painter.drawRoundedRect(QRectF(16, 99, 340, 39), 8, 8);
        painter.setPen(Qt::white);
        painter.drawText(QRectF(26, 108, 327, 23), Qt::AlignLeft,
            QStringLiteral("Инциденты: %1 · Порча: %2 · Задержки: %3")
                .arg(incidents).arg(damaged.size()).arg(delays));
    }
    if (!selected_.isEmpty()) {
        const QRectF detailRect(width() - 300, 15, 282, 112);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(17, 48, 65, 225));
        painter.drawRoundedRect(detailRect, 10, 10);
        painter.setPen(Qt::white);
        painter.drawText(detailRect.adjusted(12, 9, -12, -9),
                         Qt::AlignLeft | Qt::TextWordWrap, selected_);
    }
    painter.setPen(QColor("#395969"));
    painter.drawText(QRectF(16, height() - 28, width() - 20, 22), Qt::AlignLeft,
        QStringLiteral("ЛКМ — вращать · Щелчок — выбрать объект · Колесо — приблизить · R — сброс камеры"));
}

void Warehouse3DView::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        rotating_ = true;
        mouseStart_ = event->position().toPoint();
        lastMouse_ = mouseStart_;
        setFocus();
    }
}

void Warehouse3DView::mouseMoveEvent(QMouseEvent *event)
{
    if (!rotating_) return;
    const QPoint current = event->position().toPoint();
    if ((current - mouseStart_).manhattanLength() > 3) {
        yaw_ += (current.x() - lastMouse_.x()) * 0.009;
        pitch_ = std::clamp(pitch_ + (current.y() - lastMouse_.y()) * 0.006,
                            0.18, 1.17);
        update();
    }
    lastMouse_ = current;
}

void Warehouse3DView::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) return;
    rotating_ = false;
    const QPointF point = event->position();
    if ((point - QPointF(mouseStart_)).manhattanLength() > 5) return;
    double best = 58 * 58;
    QString chosen;
    for (const HotSpot &hotspot : hotspots_) {
        const QPointF difference = point - hotspot.position;
        const double distance = QPointF::dotProduct(difference, difference);
        if (distance < best) { best = distance; chosen = hotspot.description; }
    }
    selected_ = chosen;
    emit selectionChanged(chosen);
    update();
}

void Warehouse3DView::mouseDoubleClickEvent(QMouseEvent *) { resetCamera(); }

void Warehouse3DView::wheelEvent(QWheelEvent *event)
{
    zoom_ = std::clamp(zoom_ * (event->angleDelta().y() > 0 ? 1.11 : 0.90), 0.38, 2.0);
    update();
    event->accept();
}

void Warehouse3DView::keyPressEvent(QKeyEvent *event)
{
    switch (event->key()) {
    case Qt::Key_R: resetCamera(); break;
    case Qt::Key_Left: yaw_ -= 0.12; update(); break;
    case Qt::Key_Right: yaw_ += 0.12; update(); break;
    case Qt::Key_Up: pitch_ = std::min(1.17, pitch_ + 0.08); update(); break;
    case Qt::Key_Down: pitch_ = std::max(0.18, pitch_ - 0.08); update(); break;
    case Qt::Key_Space:
        if (timer_.isActive()) timer_.stop(); else timer_.start();
        break;
    default: QWidget::keyPressEvent(event); return;
    }
    event->accept();
}
