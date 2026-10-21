#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include "simulationengine.h"

#include <QJsonObject>
#include <QMainWindow>

class QDateEdit;
class QDoubleSpinBox;
class QComboBox;
class QLabel;
class QPushButton;
class QSpinBox;
class QTableWidget;
class QTabWidget;
class QTextEdit;
class QTimer;
class OptimizationWorker;
class QCloseEvent;
class QWidget;

QT_BEGIN_NAMESPACE
namespace Ui { class MainWindow; }
QT_END_NAMESPACE

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

private:
    void createInterface();
    QWidget *createSettingsPage();
    QWidget *createCatalogPage();
    QWidget *createCustomersPage();
    QWidget *createDashboardPage();
    QWidget *createOrdersPage();
    QWidget *createFinancePage();
    void connectDirtySignals();
    void setScenarioReady(bool ready);
    void validateDraft();
    void finishOptimization(bool success, const Pharmacy::OptimizationResult &result, const QString &error);
    void markDirty();
    void loadInitialData();
    void restoreLocalDraft();
    void saveLocalDraft();
    QJsonObject makeLocalDraft() const;
    void closeEvent(QCloseEvent *event) override;
    void startScenario();
    void stepScenario();
    void runScenario();
    void optimizeScenario();
    void exportReport();
    void loadConfigObject(const QJsonObject &config);
    bool collectConfig(QJsonObject *config, QString *error) const;
    void refreshResults();
    void showOrderDetails();
    void showDayDetails();
    void editMedicineRecord(int row);
    void editBatchRecord(int row);
    void editCustomerRecord(int row);
    void editRegularPurchaseRecord(int row);
    void editMedicine();
    void editBatch();
    void editCustomer();
    void editRegularPurchase();
    void addMedicine();
    void addBatch();
    void addCustomer();
    void addRegularPurchase();

    Ui::MainWindow *ui_ = nullptr;
    Pharmacy::SimulationEngine engine_;
    QJsonObject lastOptimization_;
    bool scenarioReady_ = false;
    bool changingWidgets_ = false;
    QTabWidget *tabs_ = nullptr;
    QSpinBox *daysInput_ = nullptr;
    QSpinBox *couriersInput_ = nullptr;
    QDoubleSpinBox *seedInput_ = nullptr;
    QDateEdit *startInput_ = nullptr;
    QDoubleSpinBox *markupInput_ = nullptr;
    QDoubleSpinBox *discountInput_ = nullptr;
    QDoubleSpinBox *courierCostInput_ = nullptr;
    QDoubleSpinBox *fixedCostInput_ = nullptr;
    QDoubleSpinBox *taxInput_ = nullptr;
    QComboBox *taxRegimeInput_ = nullptr;
    QComboBox *vatModeInput_ = nullptr;
    QDoubleSpinBox *supplierDelayInput_ = nullptr;
    QDoubleSpinBox *courierIncidentInput_ = nullptr;
    QDoubleSpinBox *stockDamageInput_ = nullptr;
    QDoubleSpinBox *courierIncidentCostInput_ = nullptr;
    QTableWidget *medicinesTable_ = nullptr;
    QTableWidget *batchesTable_ = nullptr;
    QTableWidget *customersTable_ = nullptr;
    QTableWidget *purchasesTable_ = nullptr;
    QTableWidget *stockTable_ = nullptr;
    QTableWidget *currentBatchesTable_ = nullptr;
    QTableWidget *daysTable_ = nullptr;
    QTableWidget *ordersTable_ = nullptr;
    QTableWidget *couriersTable_ = nullptr;
    QTextEdit *orderDetails_ = nullptr;
    QTextEdit *dayDetails_ = nullptr;
    QTextEdit *optimizationDetails_ = nullptr;
    QLabel *statusLabel_ = nullptr;
    QLabel *dayLabel_ = nullptr;
    QLabel *deliveredLabel_ = nullptr;
    QLabel *revenueLabel_ = nullptr;
    QLabel *profitLabel_ = nullptr;
    QLabel *minimumCouriersLabel_ = nullptr;
    QLabel *writeOffLabel_ = nullptr;
    QLabel *courierCostsLabel_ = nullptr;
    QLabel *fixedCostsLabel_ = nullptr;
    QLabel *taxLabel_ = nullptr;
    QLabel *vatLabel_ = nullptr;
    QLabel *damageLabel_ = nullptr;
    QLabel *incidentLabel_ = nullptr;
    QWidget *chart_ = nullptr;
    QTimer *autoSaveTimer_ = nullptr;
    QTimer *validationTimer_ = nullptr;
    OptimizationWorker *optimizationWorker_ = nullptr;
    bool optimizing_ = false;
    QPushButton *startButton_ = nullptr;
    QLabel *validationLabel_ = nullptr;
    QPushButton *stepButton_ = nullptr;
    QPushButton *runButton_ = nullptr;
    QPushButton *optimizeButton_ = nullptr;
    QPushButton *exportButton_ = nullptr;
};
#endif // MAINWINDOW_H
