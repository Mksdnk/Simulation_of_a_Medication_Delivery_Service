#ifndef PHARMACYTYPES_H
#define PHARMACYTYPES_H

#include <QDate>
#include <QString>
#include <QVector>

namespace Pharmacy {

enum class OrderChannel { Phone, Fax, Email, Planned };

struct Medicine {
    int id = 0;
    QString name;
    QString dosage;
    QString form;
    QString group;
    qint64 wholesalePriceKopecks = 0;
    int reorderThreshold = 0;
    int targetStock = 0;
    int shelfLifeMonths = 24;
};

struct StockBatch {
    int medicineId = 0;
    int quantity = 0;
    QDate expiresOn;
};

struct RegularPurchase {
    int medicineId = 0;
    int quantity = 0;
    int everyDays = 0;
    int firstDay = 1; // Day on which the first order is accepted.
};

struct Customer {
    int id = 0;
    QString surname;
    QString phone;
    QString address;
    QString discountCard;
    QVector<RegularPurchase> regularPurchases;
};

struct AllocatedPart {
    int quantity = 0;
    qint64 unitRetailKopecks = 0; // After markup and possible half-price markdown, before discounts.
    qint64 unitWholesaleKopecks = 0;
    QDate expiresOn;
    bool markedDown = false;
};

struct OrderLine {
    int medicineId = 0;
    int requestedQuantity = 0;
    QVector<AllocatedPart> allocated;

    int fulfilledQuantity() const
    {
        int result = 0;
        for (const AllocatedPart &part : allocated) result += part.quantity;
        return result;
    }
};

struct Order {
    int id = 0;
    int placedDay = 0;
    int deliveryDay = 0;
    int customerId = 0; // Zero means a generated, non-registered buyer.
    OrderChannel channel = OrderChannel::Phone;
    QString surname;
    QString phone;
    QString address;
    QString discountCard;
    bool regularCustomer = false;
    QVector<OrderLine> lines;
    qint64 subtotalKopecks = 0;
    double discountPercent = 0;
    qint64 discountKopecks = 0;
    qint64 totalKopecks = 0;
    qint64 wholesaleCostKopecks = 0;
    int courierId = 0; // Zero until delivery; zero for an unfulfilled order.

    int fulfilledQuantity() const
    {
        int result = 0;
        for (const OrderLine &line : lines) result += line.fulfilledQuantity();
        return result;
    }
};

struct SupplyRequest {
    int id = 0;
    int medicineId = 0;
    int quantity = 0;
    int orderedDay = 0;
    int arrivalDay = 0;
    bool received = false;
    bool delayed = false;
};

struct ExpiredItem {
    int medicineId = 0;
    int quantity = 0;
    qint64 lossKopecks = 0;
};

struct StockStatus {
    int medicineId = 0;
    int quantity = 0;
    int markedDownQuantity = 0;
};

struct DayResult {
    int day = 0;
    QDate date;
    QVector<int> acceptedOrderIds;
    QVector<int> deliveredOrderIds;
    QVector<int> courierLoads;
    QVector<SupplyRequest> receivedSupplies;
    QVector<SupplyRequest> newSupplyRequests;
    QVector<ExpiredItem> expired;
    QVector<ExpiredItem> damaged;
    QVector<StockStatus> stock;
    qint64 revenueKopecks = 0;
    qint64 soldWholesaleKopecks = 0;
    qint64 writeOffKopecks = 0;
    qint64 damageCostKopecks = 0;
    qint64 courierCostKopecks = 0;
    int courierIncidents = 0;
    qint64 courierIncidentCostKopecks = 0;
    qint64 fixedCostKopecks = 0;
    qint64 vatOutputKopecks = 0;
    qint64 vatInputCreditKopecks = 0;
    qint64 vatPayableKopecks = 0;
    qint64 profitTaxKopecks = 0;
    qint64 netProfitKopecks = 0;
};

struct SimulationSettings {
    int days = 0;
    int couriers = 0;
    QDate startDate;
    double markupPercent = 0;
    double cardDiscountPercent = 0;
    qint64 courierCostPerDeliveryKopecks = 0;
    qint64 dailyFixedCostKopecks = 0;
    qint64 courierIncidentCostKopecks = 0;
    double profitTaxPercent = 0;
    // Russian 2026 tax profiles are simplified scenarios, not tax accounting.
    QString taxRegime = QStringLiteral("scenario");
    QString vatMode = QStringLiteral("none");
    double supplierDelayChancePercent = 0;
    double courierIncidentChancePercent = 0;
    double stockDamageChancePercent = 0;
    quint32 seed = 1;
};

} // namespace Pharmacy

#endif // PHARMACYTYPES_H
