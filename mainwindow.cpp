#include "mainwindow.h"
#include "ui_mainwindow.h"
#include "optimizationworker.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QComboBox>
#include <QDateEdit>
#include <QLineEdit>
#include <QDialogButtonBox>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QFile>
#include <QCloseEvent>
#include <QIcon>
#include <QPixmap>
#include <QSettings>
#include <QTimer>
#include <QPrinter>
#include <QPageSize>
#include <QTextDocument>
#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSpinBox>
#include <QSplitter>
#include <QStatusBar>
#include <QTabWidget>
#include <QTableWidget>
#include <QTextEdit>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <functional>
#include <utility>

namespace {

QTableWidget *makeTable(const QStringList &headers, bool editable)
{
    auto *table = new QTableWidget(0, headers.size());
    table->setHorizontalHeaderLabels(headers);
    table->setAlternatingRowColors(true);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(editable
        ? QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed
        : QAbstractItemView::NoEditTriggers);
    table->horizontalHeader()->setStretchLastSection(true);
    table->verticalHeader()->setVisible(false);
    table->setMinimumHeight(190);
    return table;
}

void appendRow(QTableWidget *table, const QStringList &values)
{
    const int row = table->rowCount();
    table->insertRow(row);
    for (int col = 0; col < table->columnCount(); ++col) {
        auto *item = new QTableWidgetItem(col < values.size() ? values[col] : QString());
        table->setItem(row, col, item);
    }
}

QString cell(const QTableWidget *table, int row, int col)
{
    const QTableWidgetItem *item = table->item(row, col);
    return item ? item->text().trimmed() : QString();
}

int nextId(const QTableWidget *table)
{
    int id = 0;
    for (int row = 0; row < table->rowCount(); ++row)
        id = std::max(id, cell(table, row, 0).toInt());
    return id + 1;
}

QString money(qint64 kopecks)
{
    const bool negative = kopecks < 0;
    const quint64 absolute = negative ? static_cast<quint64>(-(kopecks + 1)) + 1
                                      : static_cast<quint64>(kopecks);
    return QStringLiteral("%1%2,%3 ₽")
        .arg(negative ? QStringLiteral("−") : QString())
        .arg(absolute / 100)
        .arg(absolute % 100, 2, 10, QLatin1Char('0'));
}

qint64 asMoney(const QJsonObject &object, const char *key)
{
    return object.value(QLatin1String(key)).toInteger();
}

QString rublesInput(qint64 kopecks)
{
    return QString::number(kopecks / 100.0, 'f', 2);
}

QString channelLabel(const QString &key)
{
    if (key == QLatin1String("phone")) return QStringLiteral("Телефон");
    if (key == QLatin1String("fax")) return QStringLiteral("Факс");
    if (key == QLatin1String("email")) return QStringLiteral("Email");
    return QStringLiteral("Плановый");
}

bool readIntCell(const QTableWidget *table, int row, int col, int *result, QString *error)
{
    bool ok = false;
    const int value = cell(table, row, col).toInt(&ok);
    if (!ok) {
        *error = QStringLiteral("Таблица «%1», строка %2, колонка %3: требуется целое число")
            .arg(table->horizontalHeaderItem(0)->text()).arg(row + 1).arg(col + 1);
        return false;
    }
    *result = value;
    return true;
}

bool readMoneyCell(const QTableWidget *table, int row, int col,
                   qint64 *result, QString *error)
{
    const QString entry = cell(table, row, col).replace(',', '.');
    const QRegularExpression re(QStringLiteral(R"(^(\d+)(?:\.(\d{1,2}))?$)"));
    const auto match = re.match(entry);
    bool ok = false;
    const qint64 whole = match.hasMatch() ? match.captured(1).toLongLong(&ok) : 0;
    if (!ok || whole > 10000000) {
        *error = QStringLiteral("Строка %1, цена: укажите рубли с точностью до двух знаков")
            .arg(row + 1);
        return false;
    }
    const QString fraction = match.captured(2).leftJustified(2, QLatin1Char('0'));
    *result = whole * 100 + fraction.toInt();
    return true;
}

QPushButton *button(const QString &label, const QString &name = QString(),
                    const QString &iconFile = QString())
{
    auto *result = new QPushButton(label);
    if (!name.isEmpty()) result->setObjectName(name);
    if (!iconFile.isEmpty()) {
        result->setIcon(QIcon(iconFile));
        result->setIconSize(QSize(24, 24));
    }
    result->setMinimumHeight(38);
    return result;
}

QWidget *pageIntro(const QString &resource, const QString &title, const QString &subtitle)
{
    auto *box = new QFrame;
    box->setObjectName(QStringLiteral("pageIntro"));
    auto *bar = new QHBoxLayout(box);
    bar->setContentsMargins(16, 9, 16, 9);
    auto *image = new QLabel;
    image->setFixedSize(54, 54);
    image->setPixmap(QPixmap(resource).scaled(54, 54, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    bar->addWidget(image);
    auto *texts = new QVBoxLayout;
    texts->setSpacing(2);
    auto *heading = new QLabel(title);
    heading->setObjectName(QStringLiteral("sectionTitle"));
    auto *description = new QLabel(subtitle);
    description->setObjectName(QStringLiteral("pageHint"));
    description->setWordWrap(true);
    texts->addWidget(heading);
    texts->addWidget(description);
    bar->addLayout(texts, 1);
    return box;
}

QWidget *tableSection(const QString &title, QTableWidget *table,
                      const QString &addLabel, QWidget *parent,
                      const std::function<void()> &onAdd,
                      const QString &iconFile = QString(),
                      const std::function<void()> &onEdit = {})
{
    auto *section = new QWidget(parent);
    auto *layout = new QVBoxLayout(section);
    auto *bar = new QHBoxLayout;
    auto *heading = new QLabel(title);
    heading->setObjectName(QStringLiteral("sectionTitle"));
    bar->addWidget(heading);
    bar->addStretch();
    if (!addLabel.isEmpty()) {
        auto *add = button(addLabel, QString(), iconFile);
        bar->addWidget(add);
        QObject::connect(add, &QPushButton::clicked, section, [onAdd] { onAdd(); });
        if (onEdit) {
            auto *edit = button(QStringLiteral("Изменить"));
            bar->addWidget(edit);
            QObject::connect(edit, &QPushButton::clicked, section, [onEdit] { onEdit(); });
            QObject::connect(table, &QTableWidget::cellDoubleClicked, section,
                [onEdit](int, int) { onEdit(); });
        }
        auto *remove = button(QStringLiteral("Удалить строку"));
        remove->setToolTip(QStringLiteral("Удалить выделенную запись"));
        bar->addWidget(remove);
        QObject::connect(remove, &QPushButton::clicked, section, [table] {
            if (table->currentRow() < 0) return;
            if (QMessageBox::question(table, QStringLiteral("Подтверждение удаления"),
                QStringLiteral("Удалить выбранную запись? Связанные данные нужно проверить перед запуском."),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes)
                table->removeRow(table->currentRow());
        });
    }
    layout->addLayout(bar);
    layout->addWidget(table);
    return section;
}

class ProfitChart final : public QWidget {
public:
    explicit ProfitChart(QWidget *parent = nullptr) : QWidget(parent) { setMinimumHeight(240); }

    void setResults(const QJsonArray &days)
    {
        revenue_.clear();
        profit_.clear();
        for (const QJsonValue &entry : days) {
            const QJsonObject day = entry.toObject();
            revenue_.append(static_cast<double>(asMoney(day, "revenueKopecks")) / 100.0);
            profit_.append(static_cast<double>(asMoney(day, "netProfitKopecks")) / 100.0);
        }
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.fillRect(rect(), QColor("#ffffff"));
        painter.setPen(QColor("#64748b"));
        if (revenue_.isEmpty()) {
            painter.drawText(rect(), Qt::AlignCenter, QStringLiteral("Запустите симуляцию для графика"));
            return;
        }
        const QRectF plot = QRectF(66, 18, std::max(50, width() - 90),
                                    std::max(70, height() - 68));
        double low = 0, high = 1;
        for (double v : revenue_) { low = std::min(low, v); high = std::max(high, v); }
        for (double v : profit_) { low = std::min(low, v); high = std::max(high, v); }
        if (high <= low) high = low + 1;
        const auto position = [&](int index, double value) {
            const double x = plot.left() + plot.width() * (index + 0.5) / revenue_.size();
            const double y = plot.bottom() - plot.height() * (value - low) / (high - low);
            return QPointF(x, y);
        };
        for (int i = 0; i <= 4; ++i) {
            const double y = plot.bottom() - i * plot.height() / 4;
            painter.setPen(QColor("#e2e8f0"));
            painter.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
            painter.setPen(QColor("#64748b"));
            painter.drawText(QRectF(0, y - 8, 59, 18), Qt::AlignRight,
                             QString::number((low + (high - low) * i / 4) / 1000, 'f', 1) + "k");
        }
        const auto draw = [&](const QVector<double> &values, const QColor &color) {
            QPainterPath path;
            for (int i = 0; i < values.size(); ++i) {
                const QPointF point = position(i, values[i]);
                if (i == 0) path.moveTo(point);
                else path.lineTo(point);
            }
            painter.setPen(QPen(color, 2.5));
            painter.drawPath(path);
            painter.setBrush(color);
            for (int i = 0; i < values.size(); ++i)
                painter.drawEllipse(position(i, values[i]), 3, 3);
        };
        draw(revenue_, QColor("#0d9488"));
        draw(profit_, QColor("#6366f1"));
        painter.setPen(QColor("#64748b"));
        for (int i = 0; i < revenue_.size(); ++i)
            painter.drawText(QRectF(position(i, low).x() - 15, plot.bottom() + 5, 30, 20),
                             Qt::AlignCenter, QString::number(i + 1));
        painter.setPen(QColor("#0d9488"));
        painter.drawText(QRectF(plot.left(), height() - 23, 160, 20),
                         Qt::AlignLeft, QStringLiteral("● Выручка"));
        painter.setPen(QColor("#6366f1"));
        painter.drawText(QRectF(plot.left() + 140, height() - 23, 160, 20),
                         Qt::AlignLeft, QStringLiteral("● Прибыль"));
    }

private:
    QVector<double> revenue_;
    QVector<double> profit_;
};

} // namespace

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent), ui_(new Ui::MainWindow)
{
    ui_->setupUi(this);
    createInterface();
    autoSaveTimer_ = new QTimer(this);
    autoSaveTimer_->setSingleShot(true);
    autoSaveTimer_->setInterval(650);
    connect(autoSaveTimer_, &QTimer::timeout, this, &MainWindow::saveLocalDraft);
    connectDirtySignals();
    loadInitialData();
    restoreLocalDraft();
    validationTimer_ = new QTimer(this);
    validationTimer_->setSingleShot(true);
    validationTimer_->setInterval(300);
    connect(validationTimer_, &QTimer::timeout, this, &MainWindow::validateDraft);
    validateDraft();
}

MainWindow::~MainWindow() {
    if (optimizationWorker_ && optimizationWorker_->isRunning()) optimizationWorker_->wait();
    delete ui_;
}

void MainWindow::createInterface()
{
    resize(1420, 880);
    setMinimumSize(1040, 680);
    setWindowTitle(QStringLiteral("ФармаЛогистика — симулятор доставки лекарств"));
    setWindowIcon(QIcon(QStringLiteral(":/icons/brand_mark.png")));
    setStyleSheet(QStringLiteral(R"(
      QMainWindow, QWidget { background: #f4f7fb; color: #183047; font-size: 12px; }
      QLabel#hero { font-size: 25px; font-weight: 700; color: #ffffff; background: transparent; }
      QLabel#heroHint { color: #d4edf1; background: transparent; font-size: 12px; }
      QLabel#pageHint { color: #718096; font-size: 12px; }
      QFrame#pageIntro { background: #f0f7fb; border: 1px solid #daebef; border-radius: 10px; }
      QFrame#pageIntro QLabel { background:transparent; }
      QLabel#sectionTitle { font-size: 16px; font-weight: 700; }
      QLabel#statLabel { font-size: 18px; font-weight: 700; color: #0d6e72; }
      QPushButton { border: 1px solid #cbd5e1; border-radius: 7px; padding: 6px 12px; background: #ffffff; }
      QPushButton:hover { background: #e5f4f5; border-color: #0d9488; }
      QPushButton#primary { color: white; background: #0f766e; border-color: #0f766e; font-weight: 600; }
      QPushButton#primary:hover { background: #115e59; }
      QPushButton:disabled { color: #94a3b8; background: #e2e8f0; }
      QTabWidget::pane { border: 1px solid #dce5ee; background: white; border-radius: 7px; }
      QTabBar::tab { background: #e8eef4; padding: 10px 13px; border-radius: 6px; margin-right: 3px; min-width: 93px; }
      QTabBar::tab:selected { background: #0f766e; color: white; }
      QTableWidget, QTextEdit, QSpinBox, QDoubleSpinBox, QDateEdit { background: white; border: 1px solid #d9e2ec; border-radius: 5px; }
      QHeaderView::section { background: #eaf1f5; font-weight: 600; padding: 6px; border: none; border-right: 1px solid #d9e2ec; }
    )"));

    auto *root = new QVBoxLayout(ui_->centralwidget);
    root->setContentsMargins(18, 16, 18, 12);
    root->setSpacing(11);
    auto *hero = new QFrame;
    hero->setObjectName(QStringLiteral("brandHeader"));
    hero->setStyleSheet(QStringLiteral(
        "QFrame#brandHeader { background: qlineargradient(x1:0,y1:0,x2:1,y2:0,stop:0 #112f50,stop:1 #0e7779); border-radius:14px; }"));
    auto *heroLayout = new QHBoxLayout(hero);
    heroLayout->setContentsMargins(20, 10, 22, 10);
    auto *brandImage = new QLabel;
    brandImage->setFixedSize(112, 96);
    brandImage->setStyleSheet(QStringLiteral("background: transparent;"));
    brandImage->setPixmap(QPixmap(QStringLiteral(":/icons/brand_mark.png"))
        .scaled(110, 92, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    heroLayout->addWidget(brandImage);
    auto *heroText = new QVBoxLayout;
    auto *heading = new QLabel(QStringLiteral("ФармаЛогистика"));
    heading->setObjectName(QStringLiteral("hero"));
    auto *subtitle = new QLabel(QStringLiteral("Симулятор службы доставки лекарств · склад, курьеры, экономика и риски"));
    subtitle->setObjectName(QStringLiteral("heroHint"));
    heroText->addWidget(heading);
    heroText->addWidget(subtitle);
    heroLayout->addLayout(heroText, 1);
    auto *brandTag = new QLabel(QStringLiteral("РАБОЧАЯ ПАНЕЛЬ"));
    brandTag->setStyleSheet(QStringLiteral("color:#dbf4f2; background:transparent; font-weight:600;"));
    heroLayout->addWidget(brandTag);
    root->addWidget(hero);

    auto *actions = new QHBoxLayout;
    actions->setSpacing(8);
    startButton_ = button(QStringLiteral("Начать / перезапустить"), QStringLiteral("primary"),
                               QStringLiteral(":/icons/simulation.png"));
    stepButton_ = button(QStringLiteral("Следующий день"), QString(), QStringLiteral(":/icons/simulation.png"));
    runButton_ = button(QStringLiteral("До конца"), QString(), QStringLiteral(":/icons/couriers.png"));
    optimizeButton_ = button(QStringLiteral("Подобрать параметры"), QString(), QStringLiteral(":/icons/finance.png"));
    exportButton_ = button(QStringLiteral("Отчёт PDF"), QString(), QStringLiteral(":/icons/dashboard.png"));
    for (QPushButton *action : {startButton_, stepButton_, runButton_, optimizeButton_, exportButton_})
        actions->addWidget(action);
    actions->addStretch();
    root->addLayout(actions);
    connect(startButton_, &QPushButton::clicked, this, &MainWindow::startScenario);
    connect(stepButton_, &QPushButton::clicked, this, &MainWindow::stepScenario);
    connect(runButton_, &QPushButton::clicked, this, &MainWindow::runScenario);
    connect(optimizeButton_, &QPushButton::clicked, this, &MainWindow::optimizeScenario);
    connect(exportButton_, &QPushButton::clicked, this, &MainWindow::exportReport);

    tabs_ = new QTabWidget;
    tabs_->setIconSize(QSize(25, 25));
    tabs_->addTab(createSettingsPage(), QIcon(QStringLiteral(":/icons/simulation.png")), QStringLiteral("Параметры"));
    tabs_->addTab(createCatalogPage(), QIcon(QStringLiteral(":/icons/medicine.png")), QStringLiteral("Лекарства"));
    tabs_->addTab(createCustomersPage(), QIcon(QStringLiteral(":/icons/customers.png")), QStringLiteral("Покупатели"));
    tabs_->addTab(createDashboardPage(), QIcon(QStringLiteral(":/icons/warehouse.png")), QStringLiteral("Склад и дни"));
    tabs_->addTab(createOrdersPage(), QIcon(QStringLiteral(":/icons/orders.png")), QStringLiteral("Заказы"));
    tabs_->addTab(createFinancePage(), QIcon(QStringLiteral(":/icons/finance.png")), QStringLiteral("Финансы"));
    root->addWidget(tabs_, 1);
    statusLabel_ = new QLabel;
    root->addWidget(statusLabel_);
    validationLabel_ = new QLabel;
    validationLabel_->setWordWrap(true);
    validationLabel_->setStyleSheet(QStringLiteral("color:#9f1239;font-weight:600;"));
    root->addWidget(validationLabel_);
    statusBar()->showMessage(QStringLiteral("Все правки сохраняются автоматически. Для работы не нужны JSON-файлы."));
    setScenarioReady(false);
}

QWidget *MainWindow::createSettingsPage()
{
    auto *page = new QWidget;
    auto *outer = new QVBoxLayout(page);
    outer->setContentsMargins(0, 0, 0, 0);
    auto *scroll = new QScrollArea(page);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto *content = new QWidget(scroll);
    auto *layout = new QVBoxLayout(content);
    outer->addWidget(scroll);
    scroll->setWidget(content);
    layout->addWidget(pageIntro(QStringLiteral(":/icons/simulation.png"),
        QStringLiteral("Сценарий моделирования"),
        QStringLiteral("Настройте дни, курьеров, налоги, затраты и вероятности событий.")));
    auto *form = new QFormLayout;
    form->setLabelAlignment(Qt::AlignRight);
    form->setSpacing(13);
    daysInput_ = new QSpinBox; daysInput_->setRange(10, 25);
    couriersInput_ = new QSpinBox; couriersInput_->setRange(3, 9);
    startInput_ = new QDateEdit; startInput_->setCalendarPopup(true);
    startInput_->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));
    markupInput_ = new QDoubleSpinBox; markupInput_->setRange(0, 1000);
    markupInput_->setSuffix(QStringLiteral(" %"));
    discountInput_ = new QDoubleSpinBox; discountInput_->setRange(0, 9);
    discountInput_->setSuffix(QStringLiteral(" %"));
    seedInput_ = new QDoubleSpinBox; seedInput_->setRange(0, 4294967295.0);
    seedInput_->setDecimals(0); seedInput_->setSingleStep(1);
    courierCostInput_ = new QDoubleSpinBox; courierCostInput_->setRange(0, 100000);
    courierCostInput_->setDecimals(2); courierCostInput_->setSuffix(QStringLiteral(" ₽"));
    fixedCostInput_ = new QDoubleSpinBox; fixedCostInput_->setRange(0, 10000000);
    fixedCostInput_->setDecimals(2); fixedCostInput_->setSuffix(QStringLiteral(" ₽"));
    taxInput_ = new QDoubleSpinBox; taxInput_->setRange(0, 100);
    taxInput_->setSuffix(QStringLiteral(" %"));
    taxRegimeInput_ = new QComboBox;
    taxRegimeInput_->addItem(QStringLiteral("Условный налог (своя ставка)"), QStringLiteral("scenario"));
    taxRegimeInput_->addItem(QStringLiteral("Россия 2026 · УСН «Доходы» 6%"), QStringLiteral("usn_income"));
    taxRegimeInput_->addItem(QStringLiteral("Россия 2026 · УСН «Доходы − расходы» 15%"),
                             QStringLiteral("usn_income_expenses"));
    taxRegimeInput_->addItem(QStringLiteral("Россия 2026 · ОСНО, прибыль 25%"), QStringLiteral("osno"));
    vatModeInput_ = new QComboBox;
    vatModeInput_->addItem(QStringLiteral("Без НДС / освобождение"), QStringLiteral("none"));
    vatModeInput_->addItem(QStringLiteral("Лекарства: стандартная ставка 10% с вычетом"), QStringLiteral("medicine10"));
    vatModeInput_->addItem(QStringLiteral("Общая ставка 22% с вычетом"), QStringLiteral("standard22"));
    vatModeInput_->addItem(QStringLiteral("УСН: специальная ставка 5% без вычета"), QStringLiteral("usn5"));
    vatModeInput_->addItem(QStringLiteral("УСН: специальная ставка 7% без вычета"), QStringLiteral("usn7"));
    supplierDelayInput_ = new QDoubleSpinBox; supplierDelayInput_->setRange(0, 100);
    supplierDelayInput_->setSuffix(QStringLiteral(" %"));
    courierIncidentInput_ = new QDoubleSpinBox; courierIncidentInput_->setRange(0, 100);
    courierIncidentInput_->setSuffix(QStringLiteral(" %"));
    stockDamageInput_ = new QDoubleSpinBox; stockDamageInput_->setRange(0, 100);
    stockDamageInput_->setSuffix(QStringLiteral(" %"));
    courierIncidentCostInput_ = new QDoubleSpinBox;
    courierIncidentCostInput_->setRange(0, 100000);
    courierIncidentCostInput_->setSuffix(QStringLiteral(" ₽"));
    courierIncidentCostInput_->setDecimals(2);
    form->addRow(QStringLiteral("Продолжительность (10–25 дней)"), daysInput_);
    form->addRow(QStringLiteral("Курьеров (3–9)"), couriersInput_);
    form->addRow(QStringLiteral("Начальная дата"), startInput_);
    form->addRow(QStringLiteral("Наценка"), markupInput_);
    form->addRow(QStringLiteral("Скидка по карте"), discountInput_);
    form->addRow(QStringLiteral("Зерно генератора"), seedInput_);
    form->addRow(QStringLiteral("Расход на одну доставку"), courierCostInput_);
    form->addRow(QStringLiteral("Постоянные расходы в день"), fixedCostInput_);
    form->addRow(QStringLiteral("Налоговый режим"), taxRegimeInput_);
    form->addRow(QStringLiteral("Режим НДС"), vatModeInput_);
    form->addRow(QStringLiteral("Своя ставка для условного режима"), taxInput_);
    form->addRow(QStringLiteral("Вероятность задержки поставки"), supplierDelayInput_);
    form->addRow(QStringLiteral("Риск внепланового ремонта курьера"), courierIncidentInput_);
    form->addRow(QStringLiteral("Стоимость аварии/замены"), courierIncidentCostInput_);
    form->addRow(QStringLiteral("Риск порчи складской партии"), stockDamageInput_);
    layout->addLayout(form);
    auto *explanation = new QLabel(QStringLiteral(
        "Россия, 2026: базовые ставки УСН 6% / 15%, налога на прибыль 25%, "
        "НДС 10% на подходящие лекарства и 22% общий. НДС 5% / 7% на УСН "
        "применим только при соответствующих условиях. Освобождение УСН от НДС "
        "в 2026 году связано с лимитом доходов 20 млн ₽, оценивать его нужно "
        "с учётом прошлого года. Эта модель рассчитывает ориентиры по дням, "
        "а не декларации, страховые взносы и региональные льготы. При задержке "
        "поставщика добавляется 1–3 дня."));
    explanation->setWordWrap(true);
    explanation->setStyleSheet(QStringLiteral("color:#475569;padding:10px;background:#e8f3f3;border-radius:7px;"));
    layout->addWidget(explanation);
    layout->addStretch();
    return page;
}

QWidget *MainWindow::createCatalogPage()
{
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);
    layout->addWidget(pageIntro(QStringLiteral(":/icons/medicine.png"),
        QStringLiteral("Каталог и складские партии"),
        QStringLiteral("Добавляйте лекарства через формы; сроки годности задаются отдельно для партий.")));
    auto *split = new QSplitter(Qt::Vertical);
    medicinesTable_ = makeTable({QStringLiteral("ID"), QStringLiteral("Название"),
        QStringLiteral("Дозировка"), QStringLiteral("Форма"), QStringLiteral("Группа"),
        QStringLiteral("Опт, ₽"), QStringLiteral("Порог"), QStringLiteral("Целевой запас"),
        QStringLiteral("Срок, мес.")}, false);
    batchesTable_ = makeTable({QStringLiteral("ID лекарства"), QStringLiteral("Количество"),
                                QStringLiteral("Годен до (ГГГГ-ММ-ДД)")}, false);
    split->addWidget(tableSection(QStringLiteral("Каталог лекарств (15–35)"), medicinesTable_,
                                  QStringLiteral("+ Лекарство"), page, [this] { addMedicine(); },
                                  QStringLiteral(":/icons/medicine.png"), [this] { editMedicine(); }));
    split->addWidget(tableSection(QStringLiteral("Начальные партии"), batchesTable_,
                                  QStringLiteral("+ Партия"), page, [this] { addBatch(); },
                                  QStringLiteral(":/icons/warehouse.png"), [this] { editBatch(); }));
    split->setSizes({430, 250});
    layout->addWidget(split);
    return page;
}

QWidget *MainWindow::createCustomersPage()
{
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);
    layout->addWidget(pageIntro(QStringLiteral(":/icons/customers.png"),
        QStringLiteral("Клиенты и регулярные покупки"),
        QStringLiteral("Покупателей и регулярные заказы удобно редактировать через формы выбора.")));
    auto *split = new QSplitter(Qt::Vertical);
    customersTable_ = makeTable({QStringLiteral("ID"), QStringLiteral("Фамилия"),
        QStringLiteral("Телефон"), QStringLiteral("Адрес"), QStringLiteral("Карта скидки")}, false);
    purchasesTable_ = makeTable({QStringLiteral("ID клиента"), QStringLiteral("ID лекарства"),
        QStringLiteral("Упаковок"), QStringLiteral("Каждые N дней"),
        QStringLiteral("Первый день заказа")}, false);
    split->addWidget(tableSection(QStringLiteral("Постоянные покупатели"), customersTable_,
                                  QStringLiteral("+ Клиент"), page, [this] { addCustomer(); },
                                  QStringLiteral(":/icons/customers.png"), [this] { editCustomer(); }));
    split->addWidget(tableSection(QStringLiteral("Регулярные покупки"), purchasesTable_,
                                  QStringLiteral("+ Покупка"), page, [this] { addRegularPurchase(); },
                                  QStringLiteral(":/icons/orders.png"), [this] { editRegularPurchase(); }));
    split->setSizes({350, 300});
    layout->addWidget(split);
    return page;
}

QWidget *MainWindow::createDashboardPage()
{
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);
    layout->addWidget(pageIntro(QStringLiteral(":/icons/warehouse.png"),
        QStringLiteral("Состояние склада и история дней"),
        QStringLiteral("Остатки, поставки, списания и результаты каждого дня симуляции.")));
    auto *metrics = new QHBoxLayout;
    auto addMetric = [&](const QString &name, QLabel **target) {
        auto *frame = new QFrame;
        frame->setStyleSheet(QStringLiteral("QFrame { background:white; border:1px solid #dce5ee; border-radius:10px; }"));
        auto *column = new QVBoxLayout(frame);
        auto *caption = new QLabel(name); caption->setStyleSheet(QStringLiteral("border:0;color:#64748b;"));
        *target = new QLabel(QStringLiteral("—")); (*target)->setObjectName(QStringLiteral("statLabel"));
        (*target)->setStyleSheet(QStringLiteral("border:0;"));
        column->addWidget(caption); column->addWidget(*target);
        metrics->addWidget(frame);
    };
    addMetric(QStringLiteral("Текущий день"), &dayLabel_);
    addMetric(QStringLiteral("Доставлено"), &deliveredLabel_);
    addMetric(QStringLiteral("Выручка"), &revenueLabel_);
    addMetric(QStringLiteral("Чистая прибыль"), &profitLabel_);
    addMetric(QStringLiteral("Минимум курьеров"), &minimumCouriersLabel_);
    layout->addLayout(metrics);
    auto *split = new QSplitter(Qt::Vertical);
    auto *top = new QSplitter(Qt::Horizontal);
    stockTable_ = makeTable({QStringLiteral("Лекарство"), QStringLiteral("Остаток"),
                             QStringLiteral("Из них уценено")}, false);
    currentBatchesTable_ = makeTable({QStringLiteral("Лекарство"), QStringLiteral("Упаковок"),
                                      QStringLiteral("Срок годности")}, false);
    top->addWidget(tableSection(QStringLiteral("Текущие остатки"), stockTable_, {}, page, {}));
    top->addWidget(tableSection(QStringLiteral("Партии склада"), currentBatchesTable_, {}, page, {}));
    split->addWidget(top);
    auto *bottom = new QSplitter(Qt::Horizontal);
    daysTable_ = makeTable({QStringLiteral("День"), QStringLiteral("Дата"),
        QStringLiteral("Принято"), QStringLiteral("Доставлено"), QStringLiteral("Прибыль")}, false);
    dayDetails_ = new QTextEdit; dayDetails_->setReadOnly(true);
    bottom->addWidget(tableSection(QStringLiteral("Хронология"), daysTable_, {}, page, {}));
    bottom->addWidget(dayDetails_);
    split->addWidget(bottom);
    split->setSizes({350, 350});
    layout->addWidget(split);
    connect(daysTable_, &QTableWidget::itemSelectionChanged, this, &MainWindow::showDayDetails);
    return page;
}

QWidget *MainWindow::createOrdersPage()
{
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);
    layout->addWidget(pageIntro(QStringLiteral(":/icons/orders.png"),
        QStringLiteral("История заказов и доставка"),
        QStringLiteral("Смотрите исполнение каждой заявки, выданные упаковки и курьера.")));
    auto *split = new QSplitter(Qt::Vertical);
    ordersTable_ = makeTable({QStringLiteral("№"), QStringLiteral("Принят"),
        QStringLiteral("Доставка"), QStringLiteral("Канал"), QStringLiteral("Покупатель"),
        QStringLiteral("Выдано/запрошено"), QStringLiteral("Итого"), QStringLiteral("Курьер")}, false);
    orderDetails_ = new QTextEdit; orderDetails_->setReadOnly(true);
    split->addWidget(tableSection(QStringLiteral("История заказов"), ordersTable_, {}, page, {}));
    split->addWidget(orderDetails_);
    split->setSizes({430, 260});
    layout->addWidget(split);
    connect(ordersTable_, &QTableWidget::itemSelectionChanged, this, &MainWindow::showOrderDetails);
    return page;
}

QWidget *MainWindow::createFinancePage()
{
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);
    layout->addWidget(pageIntro(QStringLiteral(":/icons/finance.png"),
        QStringLiteral("Финансовые результаты"),
        QStringLiteral("Прибыль, расходы, налоги и подбор выгодных параметров.")));
    auto *grid = new QGridLayout;
    auto metric = [&](int row, int col, const QString &title, QLabel **label) {
        auto *frame = new QFrame;
        frame->setStyleSheet(QStringLiteral("QFrame { background:white; border:1px solid #dce5ee; border-radius:9px; }"));
        auto *v = new QVBoxLayout(frame);
        v->addWidget(new QLabel(title));
        *label = new QLabel(QStringLiteral("—"));
        (*label)->setObjectName(QStringLiteral("statLabel"));
        v->addWidget(*label);
        grid->addWidget(frame, row, col);
    };
    metric(0, 0, QStringLiteral("Списания"), &writeOffLabel_);
    metric(0, 1, QStringLiteral("Стоимость доставки"), &courierCostsLabel_);
    metric(0, 2, QStringLiteral("Постоянные расходы"), &fixedCostsLabel_);
    metric(0, 3, QStringLiteral("УСН / налог на прибыль"), &taxLabel_);
    metric(0, 4, QStringLiteral("НДС к уплате"), &vatLabel_);
    metric(1, 0, QStringLiteral("Порча лекарств"), &damageLabel_);
    metric(1, 1, QStringLiteral("Непредвиденные расходы курьеров"), &incidentLabel_);
    layout->addLayout(grid);
    auto *chartLabel = new QLabel(QStringLiteral("Выручка и чистая прибыль по дням (тыс. ₽)"));
    chartLabel->setObjectName(QStringLiteral("sectionTitle"));
    layout->addWidget(chartLabel);
    chart_ = new ProfitChart;
    layout->addWidget(chart_, 1);
    auto *lower = new QSplitter(Qt::Horizontal);
    couriersTable_ = makeTable({QStringLiteral("Курьер"), QStringLiteral("Всего доставок")}, false);
    optimizationDetails_ = new QTextEdit; optimizationDetails_->setReadOnly(true);
    optimizationDetails_->setPlaceholderText(QStringLiteral("Нажмите «Подобрать параметры» после загрузки сценария"));
    lower->addWidget(tableSection(QStringLiteral("Загрузка курьеров"), couriersTable_, {}, page, {}));
    lower->addWidget(optimizationDetails_);
    lower->setSizes({300, 680});
    layout->addWidget(lower);
    return page;
}

void MainWindow::connectDirtySignals()
{
    for (QTableWidget *table : {medicinesTable_, batchesTable_, customersTable_, purchasesTable_})
        connect(table, &QTableWidget::cellChanged, this, [this] { markDirty(); });
    for (QTableWidget *table : {medicinesTable_, batchesTable_, customersTable_, purchasesTable_})
        connect(table->model(), &QAbstractItemModel::rowsRemoved,
                this, [this] { markDirty(); });
    for (QTableWidget *table : {medicinesTable_, batchesTable_, customersTable_, purchasesTable_})
        connect(table->model(), &QAbstractItemModel::rowsInserted,
                this, [this] { markDirty(); });
    for (QSpinBox *widget : {daysInput_, couriersInput_})
        connect(widget, qOverload<int>(&QSpinBox::valueChanged),
                this, [this] { markDirty(); });
    for (QDoubleSpinBox *widget : {seedInput_, markupInput_, discountInput_, courierCostInput_,
                                   fixedCostInput_, taxInput_, supplierDelayInput_,
                                   courierIncidentInput_, courierIncidentCostInput_, stockDamageInput_})
        connect(widget, qOverload<double>(&QDoubleSpinBox::valueChanged),
                this, [this] { markDirty(); });
    connect(startInput_, &QDateEdit::dateChanged, this, [this] { markDirty(); });
    connect(taxRegimeInput_, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this] {
                taxInput_->setEnabled(taxRegimeInput_->currentData().toString() == QLatin1String("scenario"));
                markDirty();
            });
    connect(vatModeInput_, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this] { markDirty(); });
}

void MainWindow::setScenarioReady(bool ready)
{
    scenarioReady_ = ready;
    if (!statusLabel_) return;
    const bool canContinue = ready && !engine_.isFinished();
    stepButton_->setEnabled(canContinue && !optimizing_);
    runButton_->setEnabled(canContinue && !optimizing_);
    optimizeButton_->setEnabled(ready && !optimizing_);
    exportButton_->setEnabled(ready && engine_.isConfigured() && !optimizing_);
    if (startButton_) startButton_->setEnabled(!optimizing_);
    statusLabel_->setText(optimizing_ ? QStringLiteral("Оптимизация выполняется в фоновом потоке…") : ready
        ? (engine_.isFinished() ? QStringLiteral("Сценарий завершён. Можно смотреть результаты или подобрать параметры.")
                                : QStringLiteral("Сценарий загружен. Можно выполнить следующий день или весь период."))
        : QStringLiteral("Нажмите «Начать / перезапустить», чтобы применить входные данные."));
}

void MainWindow::markDirty()
{
    if (changingWidgets_) return;
    setScenarioReady(false);
    lastOptimization_ = QJsonObject();
    if (autoSaveTimer_) autoSaveTimer_->start();
    if (validationTimer_) validationTimer_->start();
    statusBar()->showMessage(QStringLiteral("Изменения сохраняются автоматически. Для нового расчёта перезапустите сценарий."), 6000);
}

// All edits use dialogs; the ID column is generated and never editable.
static void setRecord(QTableWidget *table, int row, const QStringList &values)
{
    if (row < 0) { appendRow(table, values); return; }
    for (int c = 0; c < table->columnCount(); ++c)
        table->item(row, c)->setText(c < values.size() ? values[c] : QString());
}

static QLineEdit *field(const QString &value = QString())
{
    auto *edit = new QLineEdit(value);
    edit->setClearButtonEnabled(true);
    return edit;
}

static QSpinBox *numberField(int lo, int hi, int value)
{
    auto *spin = new QSpinBox;
    spin->setRange(lo, hi);
    spin->setValue(value);
    return spin;
}

static bool selectExisting(QTableWidget *table, QWidget *parent)
{
    if (table->currentRow() >= 0) return true;
    QMessageBox::information(parent, QStringLiteral("Выбор записи"),
        QStringLiteral("Сначала выделите запись, которую хотите изменить."));
    return false;
}

void MainWindow::addMedicine() { editMedicineRecord(-1); }
void MainWindow::editMedicine() { if (selectExisting(medicinesTable_, this)) editMedicineRecord(medicinesTable_->currentRow()); }
void MainWindow::editMedicineRecord(int row)
{
    QDialog dialog(this);
    dialog.setWindowTitle(row < 0 ? QStringLiteral("Новое лекарство") : QStringLiteral("Редактировать лекарство"));
    dialog.setMinimumWidth(460);
    auto *layout = new QVBoxLayout(&dialog);
    auto *form = new QFormLayout;
    const auto current = [&](int col) { return row < 0 ? QString() : cell(medicinesTable_, row, col); };
    auto *name = field(current(1));
    auto *dosage = field(current(2));
    auto *formName = field(current(3));
    auto *group = field(current(4));
    auto *price = new QDoubleSpinBox;
    price->setRange(0.01, 10000000.0);
    price->setDecimals(2);
    price->setSuffix(QStringLiteral(" ₽"));
    price->setValue(row < 0 ? 100.0 : current(5).replace(',', '.').toDouble());
    auto *threshold = numberField(0,1000000,row < 0 ? 20 : current(6).toInt());
    auto *target = numberField(0,1000000,row < 0 ? 100 : current(7).toInt());
    auto *shelfLife = numberField(1,120,row < 0 ? 24 : current(8).toInt());
    form->addRow(QStringLiteral("Название *"),name);
    form->addRow(QStringLiteral("Дозировка *"),dosage);
    form->addRow(QStringLiteral("Форма выпуска *"),formName);
    form->addRow(QStringLiteral("Фармакологическая группа *"),group);
    form->addRow(QStringLiteral("Оптовая цена"),price);
    form->addRow(QStringLiteral("Порог пополнения"),threshold);
    form->addRow(QStringLiteral("Целевой остаток"),target);
    form->addRow(QStringLiteral("Срок годности поставки, мес."),shelfLife);
    layout->addLayout(form);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        if (name->text().trimmed().isEmpty() || dosage->text().trimmed().isEmpty() ||
            formName->text().trimmed().isEmpty() || group->text().trimmed().isEmpty()) {
            QMessageBox::warning(&dialog, QStringLiteral("Недостаточно данных"),
                                 QStringLiteral("Заполните все обязательные поля.")); return;
        }
        if (target->value() < threshold->value()) {
            QMessageBox::warning(&dialog, QStringLiteral("Остатки"),
                                 QStringLiteral("Целевой остаток не может быть меньше порога.")); return;
        }
        for (int i=0;i<medicinesTable_->rowCount();++i) {
            if (i==row) continue;
            if (cell(medicinesTable_,i,1).compare(name->text().trimmed(),Qt::CaseInsensitive)==0 &&
                cell(medicinesTable_,i,2).compare(dosage->text().trimmed(),Qt::CaseInsensitive)==0 &&
                cell(medicinesTable_,i,3).compare(formName->text().trimmed(),Qt::CaseInsensitive)==0) {
                QMessageBox::warning(&dialog, QStringLiteral("Дубликат"),
                    QStringLiteral("Лекарство с таким названием, дозировкой и формой уже есть.")); return;
            }
        }
        dialog.accept();
    });
    if (dialog.exec() != QDialog::Accepted) return;
    const int id = row < 0 ? nextId(medicinesTable_) : current(0).toInt();
    setRecord(medicinesTable_,row,{QString::number(id),name->text().trimmed(),
        dosage->text().trimmed(),formName->text().trimmed(),group->text().trimmed(),
        QString::number(price->value(),'f',2),QString::number(threshold->value()),
        QString::number(target->value()),QString::number(shelfLife->value())});
    medicinesTable_->resizeColumnsToContents();
}

void MainWindow::addBatch() { editBatchRecord(-1); }
void MainWindow::editBatch() { if (selectExisting(batchesTable_, this)) editBatchRecord(batchesTable_->currentRow()); }
void MainWindow::editBatchRecord(int row)
{
    if (medicinesTable_->rowCount()==0) {
        QMessageBox::information(this,QStringLiteral("Нет лекарств"),
                                 QStringLiteral("Сначала добавьте лекарство в каталог.")); return;
    }
    QDialog dialog(this); dialog.setWindowTitle(QStringLiteral("Складская партия"));
    auto *layout=new QVBoxLayout(&dialog); auto *form=new QFormLayout;
    auto *medicine=new QComboBox;
    for (int r=0;r<medicinesTable_->rowCount();++r)
        medicine->addItem(cell(medicinesTable_,r,1)+QStringLiteral(" · ")+cell(medicinesTable_,r,2),
                          cell(medicinesTable_,r,0).toInt());
    if (row>=0) medicine->setCurrentIndex(medicine->findData(cell(batchesTable_,row,0).toInt()));
    auto *quantity=numberField(1,1000000,row<0?50:cell(batchesTable_,row,1).toInt());
    auto *expires=new QDateEdit;
    expires->setCalendarPopup(true);expires->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));
    expires->setDate(row<0?startInput_->date().addYears(1):
                     QDate::fromString(cell(batchesTable_,row,2),Qt::ISODate));
    form->addRow(QStringLiteral("Лекарство"),medicine);
    form->addRow(QStringLiteral("Упаковок"),quantity);
    form->addRow(QStringLiteral("Годен до"),expires);
    layout->addLayout(form);
    auto *buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
    connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    if (dialog.exec()!=QDialog::Accepted) return;
    setRecord(batchesTable_,row,{QString::number(medicine->currentData().toInt()),
        QString::number(quantity->value()),expires->date().toString(Qt::ISODate)});
}

void MainWindow::addCustomer() { editCustomerRecord(-1); }
void MainWindow::editCustomer() { if (selectExisting(customersTable_,this)) editCustomerRecord(customersTable_->currentRow()); }
void MainWindow::editCustomerRecord(int row)
{
    QDialog dialog(this); dialog.setWindowTitle(row<0?QStringLiteral("Новый покупатель"):
                                        QStringLiteral("Изменить покупателя"));
    dialog.setMinimumWidth(410);
    auto *layout=new QVBoxLayout(&dialog);auto *form=new QFormLayout;
    const auto current=[&](int c){return row<0?QString():cell(customersTable_,row,c);};
    auto *surname=field(current(1));auto *phone=field(current(2));
    auto *address=field(current(3));auto *card=field(current(4));
    form->addRow(QStringLiteral("Фамилия *"),surname);
    form->addRow(QStringLiteral("Телефон *"),phone);
    form->addRow(QStringLiteral("Адрес *"),address);
    form->addRow(QStringLiteral("Дисконтная карта (необязательно)"),card);
    layout->addLayout(form);
    auto *buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    connect(buttons,&QDialogButtonBox::accepted,&dialog,[&]{
        if(surname->text().trimmed().isEmpty()||phone->text().trimmed().isEmpty()||
           address->text().trimmed().isEmpty()){
            QMessageBox::warning(&dialog,QStringLiteral("Недостаточно данных"),
                QStringLiteral("Фамилия, телефон и адрес обязательны."));return;
        }
        const QString cardNumber=card->text().trimmed();
        if(!cardNumber.isEmpty()) for(int r=0;r<customersTable_->rowCount();++r)
            if(r!=row&&cell(customersTable_,r,4)==cardNumber){
                QMessageBox::warning(&dialog,QStringLiteral("Повтор карты"),
                    QStringLiteral("Этот номер карты уже занят."));return;
            }
        dialog.accept();
    });
    if(dialog.exec()!=QDialog::Accepted)return;
    setRecord(customersTable_,row,{QString::number(row<0?nextId(customersTable_):current(0).toInt()),
        surname->text().trimmed(),phone->text().trimmed(),address->text().trimmed(),card->text().trimmed()});
}

void MainWindow::addRegularPurchase() { editRegularPurchaseRecord(-1); }
void MainWindow::editRegularPurchase(){ if(selectExisting(purchasesTable_,this)) editRegularPurchaseRecord(purchasesTable_->currentRow()); }
void MainWindow::editRegularPurchaseRecord(int row)
{
    if(customersTable_->rowCount()==0 || medicinesTable_->rowCount()==0){
        QMessageBox::information(this,QStringLiteral("Не хватает данных"),
            QStringLiteral("Сначала добавьте покупателя и лекарство."));return;
    }
    QDialog dialog(this);dialog.setWindowTitle(QStringLiteral("Регулярная покупка"));
    auto *layout=new QVBoxLayout(&dialog);auto *form=new QFormLayout;
    auto *customer=new QComboBox;
    for(int i=0;i<customersTable_->rowCount();++i)
        customer->addItem(cell(customersTable_,i,1),cell(customersTable_,i,0).toInt());
    auto *medicine=new QComboBox;
    for(int i=0;i<medicinesTable_->rowCount();++i)
        medicine->addItem(cell(medicinesTable_,i,1)+QStringLiteral(" · ")+cell(medicinesTable_,i,2),
            cell(medicinesTable_,i,0).toInt());
    if(row>=0){
        customer->setCurrentIndex(customer->findData(cell(purchasesTable_,row,0).toInt()));
        medicine->setCurrentIndex(medicine->findData(cell(purchasesTable_,row,1).toInt()));
    }
    auto *qty=numberField(1,1000,row<0?1:cell(purchasesTable_,row,2).toInt());
    auto *period=numberField(1,365,row<0?7:cell(purchasesTable_,row,3).toInt());
    auto *first=numberField(1,std::max(1,daysInput_->value()-1),row<0?1:cell(purchasesTable_,row,4).toInt());
    form->addRow(QStringLiteral("Покупатель"),customer);
    form->addRow(QStringLiteral("Лекарство"),medicine);
    form->addRow(QStringLiteral("Количество упаковок"),qty);
    form->addRow(QStringLiteral("Повторять каждые N дней"),period);
    form->addRow(QStringLiteral("Первый день приёма заказа"),first);
    layout->addLayout(form);
    auto *buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
    connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    if(dialog.exec()!=QDialog::Accepted)return;
    setRecord(purchasesTable_,row,{QString::number(customer->currentData().toInt()),
        QString::number(medicine->currentData().toInt()),QString::number(qty->value()),
        QString::number(period->value()),QString::number(first->value())});
}

void MainWindow::validateDraft()
{
    if (!validationLabel_) return;
    QJsonObject config;QString error;
    bool valid=collectConfig(&config,&error);
    if(valid){
        Pharmacy::SimulationEngine validation;
        valid=validation.loadFromJson(QJsonDocument(config).toJson(QJsonDocument::Compact),&error);
    }
    if(valid){
        validationLabel_->setStyleSheet(QStringLiteral("color:#087e79;font-weight:600;"));
        validationLabel_->setText(QStringLiteral("✓ Данные корректны. Каталог: %1, покупателей: %2. Можно запускать симуляцию.")
            .arg(medicinesTable_->rowCount()).arg(customersTable_->rowCount()));
    } else {
        validationLabel_->setStyleSheet(QStringLiteral("color:#be123c;font-weight:600;"));
        validationLabel_->setText(QStringLiteral("Проверьте данные: %1").arg(error));
    }
    if (startButton_) startButton_->setEnabled(valid && !optimizing_);
}



void MainWindow::loadConfigObject(const QJsonObject &config)
{
    changingWidgets_ = true;
    lastOptimization_ = QJsonObject();
    daysInput_->setValue(config.value(QStringLiteral("days")).toInt(10));
    couriersInput_->setValue(config.value(QStringLiteral("couriers")).toInt(3));
    startInput_->setDate(QDate::fromString(config.value(QStringLiteral("startDate")).toString(), Qt::ISODate));
    markupInput_->setValue(config.value(QStringLiteral("markupPercent")).toDouble());
    discountInput_->setValue(config.value(QStringLiteral("cardDiscountPercent")).toDouble());
    seedInput_->setValue(config.value(QStringLiteral("seed")).toDouble(1));
    courierCostInput_->setValue(config.value(QStringLiteral("courierCostPerDeliveryKopecks")).toInteger() / 100.0);
    fixedCostInput_->setValue(config.value(QStringLiteral("dailyFixedCostKopecks")).toInteger() / 100.0);
    taxInput_->setValue(config.value(QStringLiteral("profitTaxPercent")).toDouble());
    const int taxIndex = taxRegimeInput_->findData(config.value(QStringLiteral("taxRegime"))
        .toString(QStringLiteral("scenario")));
    taxRegimeInput_->setCurrentIndex(std::max(0, taxIndex));
    const int vatIndex = vatModeInput_->findData(config.value(QStringLiteral("vatMode"))
        .toString(QStringLiteral("none")));
    vatModeInput_->setCurrentIndex(std::max(0, vatIndex));
    taxInput_->setEnabled(taxRegimeInput_->currentData().toString() == QLatin1String("scenario"));
    supplierDelayInput_->setValue(config.value(QStringLiteral("supplierDelayChancePercent")).toDouble());
    courierIncidentInput_->setValue(config.value(QStringLiteral("courierIncidentChancePercent")).toDouble());
    stockDamageInput_->setValue(config.value(QStringLiteral("stockDamageChancePercent")).toDouble());
    courierIncidentCostInput_->setValue(config.value(QStringLiteral("courierIncidentCostKopecks")).toInteger() / 100.0);
    for (QTableWidget *table : {medicinesTable_, batchesTable_, customersTable_, purchasesTable_})
        table->setRowCount(0);

    for (const QJsonValue &value : config.value(QStringLiteral("medicines")).toArray()) {
        const QJsonObject item = value.toObject();
        const int id = item.value(QStringLiteral("id")).toInt();
        appendRow(medicinesTable_, {QString::number(id), item.value(QStringLiteral("name")).toString(),
            item.value(QStringLiteral("dosage")).toString(), item.value(QStringLiteral("form")).toString(),
            item.value(QStringLiteral("group")).toString(),
            rublesInput(asMoney(item, "wholesalePriceKopecks")),
            QString::number(item.value(QStringLiteral("reorderThreshold")).toInt()),
            QString::number(item.value(QStringLiteral("targetStock")).toInt()),
            QString::number(item.value(QStringLiteral("shelfLifeMonths")).toInt(24))});
        for (const QJsonValue &batchValue : item.value(QStringLiteral("batches")).toArray()) {
            const QJsonObject batch = batchValue.toObject();
            appendRow(batchesTable_, {QString::number(id),
                QString::number(batch.value(QStringLiteral("quantity")).toInt()),
                batch.value(QStringLiteral("expiresOn")).toString()});
        }
    }
    for (const QJsonValue &value : config.value(QStringLiteral("customers")).toArray()) {
        const QJsonObject item = value.toObject();
        const int id = item.value(QStringLiteral("id")).toInt();
        appendRow(customersTable_, {QString::number(id),
            item.value(QStringLiteral("surname")).toString(),
            item.value(QStringLiteral("phone")).toString(),
            item.value(QStringLiteral("address")).toString(),
            item.value(QStringLiteral("discountCard")).toString()});
        for (const QJsonValue &entry : item.value(QStringLiteral("regularPurchases")).toArray()) {
            const QJsonObject purchase = entry.toObject();
            appendRow(purchasesTable_, {QString::number(id),
                QString::number(purchase.value(QStringLiteral("medicineId")).toInt()),
                QString::number(purchase.value(QStringLiteral("quantity")).toInt()),
                QString::number(purchase.value(QStringLiteral("everyDays")).toInt()),
                QString::number(purchase.value(QStringLiteral("firstDay")).toInt())});
        }
    }
    changingWidgets_ = false;
    medicinesTable_->resizeColumnsToContents();
    customersTable_->resizeColumnsToContents();
    setScenarioReady(false);
}

QJsonObject MainWindow::makeLocalDraft() const
{
    QJsonObject input{
        {QStringLiteral("days"), daysInput_->value()},
        {QStringLiteral("couriers"), couriersInput_->value()},
        {QStringLiteral("date"), startInput_->date().toString(Qt::ISODate)},
        {QStringLiteral("markup"), markupInput_->value()},
        {QStringLiteral("discount"), discountInput_->value()},
        {QStringLiteral("seed"), seedInput_->value()},
        {QStringLiteral("courierCost"), courierCostInput_->value()},
        {QStringLiteral("fixedCost"), fixedCostInput_->value()},
        {QStringLiteral("tax"), taxInput_->value()},
        {QStringLiteral("taxRegime"), taxRegimeInput_->currentData().toString()},
        {QStringLiteral("vatMode"), vatModeInput_->currentData().toString()},
        {QStringLiteral("supplierDelay"), supplierDelayInput_->value()},
        {QStringLiteral("courierIncident"), courierIncidentInput_->value()},
        {QStringLiteral("stockDamage"), stockDamageInput_->value()},
        {QStringLiteral("incidentCost"), courierIncidentCostInput_->value()}
    };
    const auto rawTable = [](const QTableWidget *table) {
        QJsonArray rows;
        for (int r = 0; r < table->rowCount(); ++r) {
            QJsonArray values;
            for (int col = 0; col < table->columnCount(); ++col)
                values.append(cell(table, r, col));
            rows.append(values);
        }
        return rows;
    };
    return QJsonObject{{QStringLiteral("version"), 1}, {QStringLiteral("settings"), input},
        {QStringLiteral("medicines"), rawTable(medicinesTable_)},
        {QStringLiteral("batches"), rawTable(batchesTable_)},
        {QStringLiteral("customers"), rawTable(customersTable_)},
        {QStringLiteral("purchases"), rawTable(purchasesTable_)}};
}

void MainWindow::saveLocalDraft()
{
    if (changingWidgets_) return;
    QSettings settings(QStringLiteral("PharmaLogistika"), QStringLiteral("MedicationDelivery"));
    settings.setValue(QStringLiteral("editorDraftV1"),
                      QJsonDocument(makeLocalDraft()).toJson(QJsonDocument::Compact));
    settings.sync();
}

void MainWindow::restoreLocalDraft()
{
    QSettings settings(QStringLiteral("PharmaLogistika"), QStringLiteral("MedicationDelivery"));
    const QByteArray raw = settings.value(QStringLiteral("editorDraftV1")).toByteArray();
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    if (!doc.isObject()) return;
    const QJsonObject draft = doc.object();
    if (draft.value(QStringLiteral("version")).toInt() != 1) return;
    const QJsonObject s = draft.value(QStringLiteral("settings")).toObject();
    if (s.isEmpty()) return;
    changingWidgets_ = true;
    daysInput_->setValue(s.value(QStringLiteral("days")).toInt(15));
    couriersInput_->setValue(s.value(QStringLiteral("couriers")).toInt(4));
    const QDate date = QDate::fromString(s.value(QStringLiteral("date")).toString(), Qt::ISODate);
    if (date.isValid()) startInput_->setDate(date);
    markupInput_->setValue(s.value(QStringLiteral("markup")).toDouble());
    discountInput_->setValue(s.value(QStringLiteral("discount")).toDouble());
    seedInput_->setValue(s.value(QStringLiteral("seed")).toDouble(1));
    courierCostInput_->setValue(s.value(QStringLiteral("courierCost")).toDouble());
    fixedCostInput_->setValue(s.value(QStringLiteral("fixedCost")).toDouble());
    taxInput_->setValue(s.value(QStringLiteral("tax")).toDouble());
    const int regime = taxRegimeInput_->findData(s.value(QStringLiteral("taxRegime")).toString());
    if (regime >= 0) taxRegimeInput_->setCurrentIndex(regime);
    const int vat = vatModeInput_->findData(s.value(QStringLiteral("vatMode")).toString());
    if (vat >= 0) vatModeInput_->setCurrentIndex(vat);
    taxInput_->setEnabled(taxRegimeInput_->currentData().toString() == QLatin1String("scenario"));
    supplierDelayInput_->setValue(s.value(QStringLiteral("supplierDelay")).toDouble());
    courierIncidentInput_->setValue(s.value(QStringLiteral("courierIncident")).toDouble());
    stockDamageInput_->setValue(s.value(QStringLiteral("stockDamage")).toDouble());
    courierIncidentCostInput_->setValue(s.value(QStringLiteral("incidentCost")).toDouble());
    const auto restoreRows = [&](QTableWidget *table, const char *key) {
        const QJsonArray rows = draft.value(QLatin1String(key)).toArray();
        table->setRowCount(0);
        for (const QJsonValue &value : rows) {
            const QJsonArray values = value.toArray();
            QStringList columns;
            for (const QJsonValue &v : values) columns.append(v.toString());
            appendRow(table, columns);
        }
    };
    restoreRows(medicinesTable_, "medicines");
    restoreRows(batchesTable_, "batches");
    restoreRows(customersTable_, "customers");
    restoreRows(purchasesTable_, "purchases");
    changingWidgets_ = false;
    setScenarioReady(false);
    statusBar()->showMessage(QStringLiteral("Восстановлены данные предыдущего сеанса. Сохранение автоматическое."), 8000);
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (optimizing_) {
        QMessageBox::information(this, QStringLiteral("Выполняется оптимизация"),
            QStringLiteral("Дождитесь завершения подбора параметров перед закрытием приложения."));
        event->ignore();
        return;
    }
    if (autoSaveTimer_) autoSaveTimer_->stop();
    saveLocalDraft();
    QMainWindow::closeEvent(event);
}

bool MainWindow::collectConfig(QJsonObject *config, QString *error) const
{
    if (!config || !error) return false;
    error->clear();
    QJsonObject result{
        {QStringLiteral("days"), daysInput_->value()},
        {QStringLiteral("couriers"), couriersInput_->value()},
        {QStringLiteral("startDate"), startInput_->date().toString(Qt::ISODate)},
        {QStringLiteral("markupPercent"), markupInput_->value()},
        {QStringLiteral("cardDiscountPercent"), discountInput_->value()},
        {QStringLiteral("seed"), seedInput_->value()},
        {QStringLiteral("courierCostPerDeliveryKopecks"), static_cast<qint64>(std::llround(courierCostInput_->value() * 100))},
        {QStringLiteral("dailyFixedCostKopecks"), static_cast<qint64>(std::llround(fixedCostInput_->value() * 100))},
        {QStringLiteral("profitTaxPercent"), taxInput_->value()},
        {QStringLiteral("taxRegime"), taxRegimeInput_->currentData().toString()},
        {QStringLiteral("vatMode"), vatModeInput_->currentData().toString()},
        {QStringLiteral("supplierDelayChancePercent"), supplierDelayInput_->value()},
        {QStringLiteral("courierIncidentChancePercent"), courierIncidentInput_->value()},
        {QStringLiteral("stockDamageChancePercent"), stockDamageInput_->value()},
        {QStringLiteral("courierIncidentCostKopecks"), static_cast<qint64>(std::llround(courierIncidentCostInput_->value() * 100))}
    };

    QHash<int, QJsonArray> batchMap;
    for (int row = 0; row < batchesTable_->rowCount(); ++row) {
        int id = 0, quantity = 0;
        if (!readIntCell(batchesTable_, row, 0, &id, error) ||
            !readIntCell(batchesTable_, row, 1, &quantity, error)) return false;
        batchMap[id].append(QJsonObject{
            {QStringLiteral("quantity"), quantity},
            {QStringLiteral("expiresOn"), cell(batchesTable_, row, 2)}});
    }
    QJsonArray medicines;
    for (int row = 0; row < medicinesTable_->rowCount(); ++row) {
        int id = 0, threshold = 0, target = 0, months = 0;
        qint64 price = 0;
        if (!readIntCell(medicinesTable_, row, 0, &id, error) ||
            !readMoneyCell(medicinesTable_, row, 5, &price, error) ||
            !readIntCell(medicinesTable_, row, 6, &threshold, error) ||
            !readIntCell(medicinesTable_, row, 7, &target, error) ||
            !readIntCell(medicinesTable_, row, 8, &months, error)) return false;
        medicines.append(QJsonObject{
            {QStringLiteral("id"), id},
            {QStringLiteral("name"), cell(medicinesTable_, row, 1)},
            {QStringLiteral("dosage"), cell(medicinesTable_, row, 2)},
            {QStringLiteral("form"), cell(medicinesTable_, row, 3)},
            {QStringLiteral("group"), cell(medicinesTable_, row, 4)},
            {QStringLiteral("wholesalePriceKopecks"), price},
            {QStringLiteral("reorderThreshold"), threshold},
            {QStringLiteral("targetStock"), target},
            {QStringLiteral("shelfLifeMonths"), months},
            {QStringLiteral("batches"), batchMap.take(id)}
        });
    }
    if (!batchMap.isEmpty()) {
        *error = QStringLiteral("Одна из партий ссылается на несуществующее лекарство (ID %1)")
            .arg(batchMap.constBegin().key());
        return false;
    }

    QHash<int, QJsonArray> purchaseMap;
    for (int row = 0; row < purchasesTable_->rowCount(); ++row) {
        int customerId = 0, medicineId = 0, quantity = 0, every = 0, first = 0;
        if (!readIntCell(purchasesTable_, row, 0, &customerId, error) ||
            !readIntCell(purchasesTable_, row, 1, &medicineId, error) ||
            !readIntCell(purchasesTable_, row, 2, &quantity, error) ||
            !readIntCell(purchasesTable_, row, 3, &every, error) ||
            !readIntCell(purchasesTable_, row, 4, &first, error)) return false;
        purchaseMap[customerId].append(QJsonObject{
            {QStringLiteral("medicineId"), medicineId},
            {QStringLiteral("quantity"), quantity},
            {QStringLiteral("everyDays"), every},
            {QStringLiteral("firstDay"), first}
        });
    }
    QJsonArray customers;
    for (int row = 0; row < customersTable_->rowCount(); ++row) {
        int id = 0;
        if (!readIntCell(customersTable_, row, 0, &id, error)) return false;
        customers.append(QJsonObject{
            {QStringLiteral("id"), id},
            {QStringLiteral("surname"), cell(customersTable_, row, 1)},
            {QStringLiteral("phone"), cell(customersTable_, row, 2)},
            {QStringLiteral("address"), cell(customersTable_, row, 3)},
            {QStringLiteral("discountCard"), cell(customersTable_, row, 4)},
            {QStringLiteral("regularPurchases"), purchaseMap.take(id)}
        });
    }
    if (!purchaseMap.isEmpty()) {
        *error = QStringLiteral("Регулярная покупка ссылается на отсутствующего клиента (ID %1)")
            .arg(purchaseMap.constBegin().key());
        return false;
    }
    result.insert(QStringLiteral("medicines"), medicines);
    result.insert(QStringLiteral("customers"), customers);
    *config = result;
    return true;
}

void MainWindow::loadInitialData()
{
    QFile example(QStringLiteral(":/examples/sample_config.json"));
    if (!example.open(QIODevice::ReadOnly)) {
        QMessageBox::critical(this, QStringLiteral("Нет примера"),
                              QStringLiteral("Не удалось открыть встроенную конфигурацию."));
        return;
    }
    const QJsonDocument document = QJsonDocument::fromJson(example.readAll());
    if (!document.isObject()) return;
    loadConfigObject(document.object());
    tabs_->setCurrentIndex(0);
}

void MainWindow::startScenario()
{
    if (optimizing_) return;
    setScenarioReady(false);
    QJsonObject data;
    QString error;
    if (!collectConfig(&data, &error) ||
        !engine_.loadFromJson(QJsonDocument(data).toJson(QJsonDocument::Compact), &error)) {
        QMessageBox::warning(this, QStringLiteral("Ошибка входных данных"), error);
        return;
    }
    setScenarioReady(true);
    validateDraft();
    lastOptimization_ = QJsonObject();
    optimizationDetails_->clear();
    refreshResults();
    tabs_->setCurrentIndex(3);
    statusBar()->showMessage(QStringLiteral("Симуляция подготовлена. Нажмите «Следующий день» или «До конца»."));
}

void MainWindow::stepScenario()
{
    if (!scenarioReady_ || optimizing_) return;
    QString error;
    if (!engine_.stepDay(&error)) {
        setScenarioReady(false);
        refreshResults();
        QMessageBox::warning(this, QStringLiteral("День не выполнен"), error);
        return;
    }
    setScenarioReady(true);
    refreshResults();
    tabs_->setCurrentIndex(3);
}

void MainWindow::runScenario()
{
    if (!scenarioReady_ || optimizing_) return;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    QApplication::processEvents();
    QString error;
    const bool success = engine_.runAll(&error);
    QApplication::restoreOverrideCursor();
    setScenarioReady(success);
    refreshResults();
    tabs_->setCurrentIndex(success ? 5 : 3);
    if (!success) QMessageBox::warning(this, QStringLiteral("Моделирование остановлено"), error);
}

void MainWindow::optimizeScenario()
{
    if (!scenarioReady_ || optimizing_ || optimizationWorker_) return;
    QJsonObject config;
    QString error;
    if (!collectConfig(&config,&error)) {
        QMessageBox::warning(this,QStringLiteral("Ошибка входных данных"),error);return;
    }
    optimizing_=true;
    setScenarioReady(scenarioReady_);
    optimizationDetails_->setPlainText(QStringLiteral(
        "Подбор идёт в фоновом потоке. Проверяются 210 сочетаний наценки и скидки, "
        "каждое в трёх повторениях. Можно просматривать таблицы и графики."));
    optimizationWorker_=new OptimizationWorker(QJsonDocument(config).toJson(QJsonDocument::Compact),this);
    auto *worker=optimizationWorker_;
    connect(worker,&QThread::finished,this,[this,worker]{
        const bool success=worker->successful();
        const QString error=worker->errorText();
        const Pharmacy::OptimizationResult result=worker->optimization();
        optimizationWorker_=nullptr;
        optimizing_=false;
        worker->deleteLater();
        finishOptimization(success,result,error);
    });
    worker->start();
}

void MainWindow::finishOptimization(bool success,
    const Pharmacy::OptimizationResult &best,const QString &error)
{
    setScenarioReady(scenarioReady_);
    validateDraft();
    if (!success) {
        optimizationDetails_->setPlainText(QStringLiteral("Подбор не выполнен: %1").arg(error));
        QMessageBox::warning(this,QStringLiteral("Оптимизация остановлена"),error);
        return;
    }
    lastOptimization_=Pharmacy::SimulationEngine::optimizationToJson(best);
    optimizationDetails_->setPlainText(QStringLiteral(
        "ЛУЧШИЕ ПАРАМЕТРЫ В ИССЛЕДОВАННОМ ДИАПАЗОНЕ\n\n"
        "Наценка: %1 %\n"
        "Скидка по карте: %2 %\n"
        "Средняя чистая прибыль: %3\n"
        "Минимум курьеров по пиковой нагрузке: %4\n"
        "Проверено комбинаций: %5, допустимых: %6\n"
        "Повторений каждой комбинации: %7\n\n"
        "Важно: это максимум только в диапазоне наценок 0–100 % с шагом 5 %, "
        "а не глобальный максимум. Оптимизация не меняет текущий пошаговый расчёт.")
        .arg(best.markupPercent).arg(best.cardDiscountPercent)
        .arg(money(best.averageNetProfitKopecks))
        .arg(best.minimumCouriers).arg(best.evaluatedCombinations)
        .arg(best.feasibleCombinations).arg(best.repetitions));
    tabs_->setCurrentIndex(5);
    statusBar()->showMessage(QStringLiteral("Подбор параметров завершён."),7000);
}


void MainWindow::exportReport()
{
    if (!engine_.isConfigured()) return;
    const QString path = QFileDialog::getSaveFileName(this,
        QStringLiteral("Экспорт финансового отчёта"), QStringLiteral("ФармаЛогистика_отчёт.pdf"),
        QStringLiteral("PDF (*.pdf)"));
    if (path.isEmpty()) return;
    QPrinter printer(QPrinter::HighResolution);
    printer.setOutputFormat(QPrinter::PdfFormat);
    printer.setOutputFileName(path);
    printer.setPageSize(QPageSize(QPageSize::A4));
    const QJsonObject result = engine_.resultToJson();
    const QJsonObject summary = result.value(QStringLiteral("summary")).toObject();
    QString html = QStringLiteral(
        "<html><head><meta charset='utf-8'></head><body style='font-family:sans-serif;color:#16324b'>"
        "<h1 style='color:#087e79'>ФармаЛогистика</h1>"
        "<p>Финансовый отчёт службы доставки лекарств</p>"
        "<table cellspacing='6' cellpadding='7' border='1' style='border-collapse:collapse'>"
        "<tr><th align='left'>Показатель</th><th align='right'>Значение</th></tr>");
    const auto row = [&](const QString &title, const QString &value) {
        return QStringLiteral("<tr><td>%1</td><td align='right'>%2</td></tr>")
            .arg(title.toHtmlEscaped(), value.toHtmlEscaped());
    };
    html += row(QStringLiteral("Доставлено заказов"),
                QString::number(summary.value(QStringLiteral("deliveredOrders")).toInt()));
    const std::pair<const char *, const char *> metrics[] = {
        {"Выручка", "revenueKopecks"},
        {"Чистая прибыль", "netProfitKopecks"},
        {"Потери от списаний", "writeOffKopecks"},
        {"Стоимость доставок", "courierCostKopecks"},
        {"Налоги", "profitTaxKopecks"},
        {"НДС", "vatPayableKopecks"}
    };
    for (const auto &metric : metrics)
        html += row(QString::fromUtf8(metric.first), money(asMoney(summary, metric.second)));
    html += QStringLiteral("</table><h2>Результаты по дням</h2>"
                           "<table cellspacing='5' cellpadding='5' border='1' style='border-collapse:collapse'>"
                           "<tr><th>День</th><th>Дата</th><th>Выручка</th><th>Прибыль</th></tr>");
    const QJsonArray days = result.value(QStringLiteral("days")).toArray();
    for (const QJsonValue &value : days) {
        const QJsonObject d = value.toObject();
        html += QStringLiteral("<tr><td>%1</td><td>%2</td><td>%3</td><td>%4</td></tr>")
            .arg(QString::number(d.value(QStringLiteral("day")).toInt()),
                 d.value(QStringLiteral("date")).toString().toHtmlEscaped(),
                 money(asMoney(d, "revenueKopecks")), money(asMoney(d, "netProfitKopecks")));
    }
    html += QStringLiteral("</table><p><i>Учебная экономическая модель. Налоговые "
                           "параметры являются сценарными оценками, а не налоговой декларацией.</i></p></body></html>");
    QTextDocument document;
    document.setHtml(html);
    document.print(&printer);
    statusBar()->showMessage(QStringLiteral("PDF-отчёт сформирован: %1").arg(path), 8000);
}

void MainWindow::refreshResults()
{
    if (!engine_.isConfigured()) return;
    const QJsonObject result = engine_.resultToJson();
    const QJsonObject summary = result.value(QStringLiteral("summary")).toObject();
    const QJsonArray days = result.value(QStringLiteral("days")).toArray();
    const QJsonArray orders = result.value(QStringLiteral("orders")).toArray();
    dayLabel_->setText(QStringLiteral("%1 / %2")
        .arg(days.size()).arg(engine_.settings().days));
    deliveredLabel_->setText(QString::number(summary.value(QStringLiteral("deliveredOrders")).toInt()));
    revenueLabel_->setText(money(asMoney(summary, "revenueKopecks")));
    profitLabel_->setText(money(asMoney(summary, "netProfitKopecks")));
    minimumCouriersLabel_->setText(QString::number(summary.value(QStringLiteral("minimumCouriers")).toInt()));
    writeOffLabel_->setText(money(asMoney(summary, "writeOffKopecks")));
    courierCostsLabel_->setText(money(asMoney(summary, "courierCostKopecks")));
    fixedCostsLabel_->setText(money(asMoney(summary, "fixedCostKopecks")));
    taxLabel_->setText(money(asMoney(summary, "profitTaxKopecks")));
    vatLabel_->setText(money(asMoney(summary, "vatPayableKopecks")));
    damageLabel_->setText(money(asMoney(summary, "damageCostKopecks")));
    incidentLabel_->setText(money(asMoney(summary, "courierIncidentCostKopecks")));
    static_cast<ProfitChart *>(chart_)->setResults(days);

    QHash<int, QString> medicineNames;
    for (const QJsonValue &value : result.value(QStringLiteral("medicines")).toArray()) {
        const QJsonObject medicine = value.toObject();
        const int id = medicine.value(QStringLiteral("id")).toInt();
        medicineNames.insert(id, medicine.value(QStringLiteral("name")).toString() +
            QStringLiteral(" · ") + medicine.value(QStringLiteral("dosage")).toString());
    }
    const auto name = [&](int id) {
        return medicineNames.value(id, QStringLiteral("ID %1").arg(id));
    };
    stockTable_->setRowCount(0);
    for (const QJsonValue &value : result.value(QStringLiteral("currentStock")).toArray()) {
        const QJsonObject item = value.toObject();
        appendRow(stockTable_, {name(item.value(QStringLiteral("medicineId")).toInt()),
            QString::number(item.value(QStringLiteral("quantity")).toInt()),
            QString::number(item.value(QStringLiteral("markedDownQuantity")).toInt())});
    }
    stockTable_->resizeColumnsToContents();

    currentBatchesTable_->setRowCount(0);
    for (const QJsonValue &value : result.value(QStringLiteral("currentBatches")).toArray()) {
        const QJsonObject item = value.toObject();
        appendRow(currentBatchesTable_, {name(item.value(QStringLiteral("medicineId")).toInt()),
            QString::number(item.value(QStringLiteral("quantity")).toInt()),
            item.value(QStringLiteral("expiresOn")).toString()});
    }
    currentBatchesTable_->resizeColumnsToContents();

    daysTable_->setRowCount(0);
    for (const QJsonValue &value : days) {
        const QJsonObject day = value.toObject();
        appendRow(daysTable_, {QString::number(day.value(QStringLiteral("day")).toInt()),
            day.value(QStringLiteral("date")).toString(),
            QString::number(day.value(QStringLiteral("acceptedOrderIds")).toArray().size()),
            QString::number(day.value(QStringLiteral("deliveredOrderIds")).toArray().size()),
            money(asMoney(day, "netProfitKopecks"))});
    }
    daysTable_->resizeColumnsToContents();

    ordersTable_->setRowCount(0);
    for (const QJsonValue &value : orders) {
        const QJsonObject order = value.toObject();
        int fulfilled = 0, requested = 0;
        for (const QJsonValue &lineValue : order.value(QStringLiteral("lines")).toArray()) {
            const QJsonObject line = lineValue.toObject();
            fulfilled += line.value(QStringLiteral("fulfilledQuantity")).toInt();
            requested += line.value(QStringLiteral("requestedQuantity")).toInt();
        }
        appendRow(ordersTable_, {QString::number(order.value(QStringLiteral("id")).toInt()),
            QString::number(order.value(QStringLiteral("placedDay")).toInt()),
            QString::number(order.value(QStringLiteral("deliveryDay")).toInt()),
            channelLabel(order.value(QStringLiteral("channel")).toString()),
            order.value(QStringLiteral("surname")).toString(),
            QStringLiteral("%1 / %2").arg(fulfilled).arg(requested),
            money(asMoney(order, "totalKopecks")),
            order.value(QStringLiteral("courierId")).toInt() == 0 ? QStringLiteral("—") :
                QString::number(order.value(QStringLiteral("courierId")).toInt())});
    }
    ordersTable_->resizeColumnsToContents();

    couriersTable_->setRowCount(0);
    const QJsonArray totals = summary.value(QStringLiteral("courierTotals")).toArray();
    for (int i = 0; i < totals.size(); ++i)
        appendRow(couriersTable_, {QStringLiteral("Курьер №%1").arg(i + 1),
            QString::number(totals[i].toInt())});
    if (!days.isEmpty()) {
        daysTable_->selectRow(days.size() - 1);
    } else {
        dayDetails_->setPlainText(QStringLiteral("Пока нет обработанных дней."));
    }
    if (!orders.isEmpty()) ordersTable_->selectRow(orders.size() - 1);
    else orderDetails_->setPlainText(QStringLiteral("Заказы появятся после первого дня."));
}

void MainWindow::showOrderDetails()
{
    const int row = ordersTable_->currentRow();
    if (row < 0 || !engine_.isConfigured()) return;
    const QJsonArray orders = engine_.resultToJson().value(QStringLiteral("orders")).toArray();
    if (row >= orders.size()) return;
    const QJsonObject order = orders[row].toObject();
    QStringList text;
    text << QStringLiteral("ЗАКАЗ №%1 · %2").arg(order.value(QStringLiteral("id")).toInt())
             .arg(channelLabel(order.value(QStringLiteral("channel")).toString()));
    text << QStringLiteral("Покупатель: %1 · %2")
                .arg(order.value(QStringLiteral("surname")).toString(),
                     order.value(QStringLiteral("phone")).toString());
    text << QStringLiteral("Адрес: %1").arg(order.value(QStringLiteral("address")).toString());
    text << QStringLiteral("Принят в день %1, доставка — день %2")
                .arg(order.value(QStringLiteral("placedDay")).toInt())
                .arg(order.value(QStringLiteral("deliveryDay")).toInt());
    for (const QJsonValue &value : order.value(QStringLiteral("lines")).toArray()) {
        const QJsonObject line = value.toObject();
        const int id = line.value(QStringLiteral("medicineId")).toInt();
        const Pharmacy::Medicine *medicine = engine_.warehouse().medicine(id);
        const QString title = medicine ? medicine->name + QStringLiteral(" · ") + medicine->dosage
                                       : QStringLiteral("Лекарство №%1").arg(id);
        text << QStringLiteral("\n%1 — запрошено: %2, выдано: %3")
                    .arg(title)
                    .arg(line.value(QStringLiteral("requestedQuantity")).toInt())
                    .arg(line.value(QStringLiteral("fulfilledQuantity")).toInt());
        for (const QJsonValue &partValue : line.value(QStringLiteral("allocated")).toArray()) {
            const QJsonObject part = partValue.toObject();
            text << QStringLiteral("   • %1 шт. × %2, годен до %3%4")
                .arg(part.value(QStringLiteral("quantity")).toInt())
                .arg(money(asMoney(part, "unitRetailKopecks")))
                .arg(part.value(QStringLiteral("expiresOn")).toString(),
                     part.value(QStringLiteral("markedDown")).toBool() ? QStringLiteral(" (уценка)") : QString());
        }
    }
    text << QStringLiteral("\nСумма без скидок: %1").arg(money(asMoney(order, "subtotalKopecks")));
    text << QStringLiteral("Скидка: %1 % (%2)")
                .arg(order.value(QStringLiteral("discountPercent")).toDouble())
                .arg(money(asMoney(order, "discountKopecks")));
    text << QStringLiteral("Итого: %1").arg(money(asMoney(order, "totalKopecks")));
    orderDetails_->setPlainText(text.join(QLatin1Char('\n')));
}

void MainWindow::showDayDetails()
{
    const int row = daysTable_->currentRow();
    if (row < 0 || !engine_.isConfigured()) return;
    const QJsonArray days = engine_.resultToJson().value(QStringLiteral("days")).toArray();
    if (row >= days.size()) return;
    const QJsonObject day = days[row].toObject();
    QStringList text;
    text << QStringLiteral("ДЕНЬ %1 · %2")
                .arg(day.value(QStringLiteral("day")).toInt())
                .arg(day.value(QStringLiteral("date")).toString());
    text << QStringLiteral("Принято заявок: %1; доставлено: %2")
                .arg(day.value(QStringLiteral("acceptedOrderIds")).toArray().size())
                .arg(day.value(QStringLiteral("deliveredOrderIds")).toArray().size());
    const QJsonArray loads = day.value(QStringLiteral("courierLoads")).toArray();
    for (int i = 0; i < loads.size(); ++i)
        text << QStringLiteral("Курьер №%1: %2 доставок").arg(i + 1).arg(loads[i].toInt());
    text << QStringLiteral("\nПоставок принято: %1; новых заявок: %2; списаний: %3")
                .arg(day.value(QStringLiteral("receivedSupplies")).toArray().size())
                .arg(day.value(QStringLiteral("newSupplyRequests")).toArray().size())
                .arg(day.value(QStringLiteral("expired")).toArray().size());
    int delayed = 0;
    for (const QJsonValue &value : day.value(QStringLiteral("newSupplyRequests")).toArray())
        if (value.toObject().value(QStringLiteral("delayed")).toBool()) ++delayed;
    text << QStringLiteral("Из новых заявок задержаны: %1").arg(delayed);
    text << QStringLiteral("Инциденты с курьерами: %1 (расходы %2)")
        .arg(day.value(QStringLiteral("courierIncidents")).toInt())
        .arg(money(asMoney(day, "courierIncidentCostKopecks")));
    for (const QJsonValue &value : day.value(QStringLiteral("newSupplyRequests")).toArray()) {
        const QJsonObject request = value.toObject();
        text << QStringLiteral("  Заявка №%1: лекарство %2, %3 шт., поступление в день %4%5")
            .arg(request.value(QStringLiteral("id")).toInt())
            .arg(request.value(QStringLiteral("medicineId")).toInt())
            .arg(request.value(QStringLiteral("quantity")).toInt())
            .arg(request.value(QStringLiteral("arrivalDay")).toInt())
            .arg(request.value(QStringLiteral("delayed")).toBool() ? QStringLiteral(" (задержка)") : QString());
    }
    for (const QJsonValue &value : day.value(QStringLiteral("receivedSupplies")).toArray()) {
        const QJsonObject request = value.toObject();
        text << QStringLiteral("  Поступила заявка №%1: лекарство %2, %3 шт.")
            .arg(request.value(QStringLiteral("id")).toInt())
            .arg(request.value(QStringLiteral("medicineId")).toInt())
            .arg(request.value(QStringLiteral("quantity")).toInt());
    }
    for (const QJsonValue &value : day.value(QStringLiteral("expired")).toArray()) {
        const QJsonObject expired = value.toObject();
        text << QStringLiteral("  Списание: лекарство %1, %2 шт., потери %3")
            .arg(expired.value(QStringLiteral("medicineId")).toInt())
            .arg(expired.value(QStringLiteral("quantity")).toInt())
            .arg(money(asMoney(expired, "lossKopecks")));
    }
    for (const QJsonValue &value : day.value(QStringLiteral("damaged")).toArray()) {
        const QJsonObject damaged = value.toObject();
        text << QStringLiteral("  Порча: лекарство %1, %2 шт., потери %3")
            .arg(damaged.value(QStringLiteral("medicineId")).toInt())
            .arg(damaged.value(QStringLiteral("quantity")).toInt())
            .arg(money(asMoney(damaged, "lossKopecks")));
    }
    text << QStringLiteral("Выручка: %1").arg(money(asMoney(day, "revenueKopecks")));
    text << QStringLiteral("Себестоимость продаж: %1").arg(money(asMoney(day, "soldWholesaleKopecks")));
    text << QStringLiteral("Списания: %1").arg(money(asMoney(day, "writeOffKopecks")));
    text << QStringLiteral("Доставка: %1").arg(money(asMoney(day, "courierCostKopecks")));
    text << QStringLiteral("Постоянные расходы: %1").arg(money(asMoney(day, "fixedCostKopecks")));
    text << QStringLiteral("Условный налог: %1").arg(money(asMoney(day, "profitTaxKopecks")));
    text << QStringLiteral("НДС начислено: %1; входящий вычет: %2; к уплате: %3")
        .arg(money(asMoney(day, "vatOutputKopecks")),
             money(asMoney(day, "vatInputCreditKopecks")),
             money(asMoney(day, "vatPayableKopecks")));
    text << QStringLiteral("\nЧИСТАЯ ПРИБЫЛЬ: %1").arg(money(asMoney(day, "netProfitKopecks")));
    dayDetails_->setPlainText(text.join(QLatin1Char('\n')));
}
