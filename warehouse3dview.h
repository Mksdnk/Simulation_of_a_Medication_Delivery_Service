#ifndef WAREHOUSE3DVIEW_H
#define WAREHOUSE3DVIEW_H

#include <QJsonObject>
#include <QPoint>
#include <QRectF>
#include <QTimer>
#include <QVector>
#include <QWidget>

class QMouseEvent;
class QWheelEvent;
class QKeyEvent;

// Interactive software-rendered 3D scene: box meshes, perspective, camera,
// depth-sorted faces and moving couriers. Requires only Qt Widgets.
class Warehouse3DView final : public QWidget {
    Q_OBJECT
public:
    explicit Warehouse3DView(QWidget *parent = nullptr);

    void setSimulationState(const QJsonObject &state);
    void setDay(int day);
    void setRacksVisible(bool value);
    void setCouriersVisible(bool value);
    void setTransportVisible(bool value);
    void setRoutesVisible(bool value);
    void resetCamera();

signals:
    void selectionChanged(const QString &description);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    struct HotSpot {
        QPointF position;
        QString description;
    };

    QJsonObject state_;
    QVector<HotSpot> hotspots_;
    QPoint mouseStart_;
    QPoint lastMouse_;
    QString selected_;
    QTimer timer_;
    int day_ = 0;
    double yaw_ = 0.56;
    double pitch_ = 0.49;
    double zoom_ = 1.0;
    double animation_ = 0.0;
    bool rotating_ = false;
    bool racksVisible_ = true;
    bool couriersVisible_ = true;
    bool transportVisible_ = true;
    bool routesVisible_ = true;
};

#endif
