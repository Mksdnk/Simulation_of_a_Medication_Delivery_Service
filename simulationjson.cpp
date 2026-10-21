#include "simulationengine.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <algorithm>
#include <cmath>

namespace Pharmacy {
namespace {

QJsonValue money(qint64 kopecks)
{
    return QJsonValue(kopecks);
}

QString channelName(OrderChannel channel)
{
    switch (channel) {
    case OrderChannel::Phone: return QStringLiteral("phone");
    case OrderChannel::Fax: return QStringLiteral("fax");
    case OrderChannel::Email: return QStringLiteral("email");
    case OrderChannel::Planned: return QStringLiteral("planned");
    }
    return QStringLiteral("phone");
}

QJsonObject supplyJson(const SupplyRequest &request)
{
    return {{QStringLiteral("id"), request.id},
            {QStringLiteral("medicineId"), request.medicineId},
            {QStringLiteral("quantity"), request.quantity},
            {QStringLiteral("orderedDay"), request.orderedDay},
            {QStringLiteral("arrivalDay"), request.arrivalDay},
            {QStringLiteral("received"), request.received},
            {QStringLiteral("delayed"), request.delayed}};
}

QJsonArray intArray(const QVector<int> &values)
{
    QJsonArray result;
    for (int value : values) result.append(value);
    return result;
}

QJsonArray stockArray(const QVector<StockStatus> &values)
{
    QJsonArray result;
    for (const StockStatus &item : values) {
        result.append(QJsonObject{
            {QStringLiteral("medicineId"), item.medicineId},
            {QStringLiteral("quantity"), item.quantity},
            {QStringLiteral("markedDownQuantity"), item.markedDownQuantity}
        });
    }
    return result;
}

} // namespace

QJsonObject SimulationEngine::resultToJson() const
{
    QJsonObject root;
    root.insert(QStringLiteral("configured"), configured_);
    root.insert(QStringLiteral("finished"), isFinished());
    root.insert(QStringLiteral("failed"), failed_);
    if (!configured_) return root;

    root.insert(QStringLiteral("nextDay"), nextDay_);
    root.insert(QStringLiteral("settings"), QJsonObject{
        {QStringLiteral("days"), settings_.days},
        {QStringLiteral("couriers"), settings_.couriers},
        {QStringLiteral("startDate"), settings_.startDate.toString(Qt::ISODate)},
        {QStringLiteral("markupPercent"), settings_.markupPercent},
        {QStringLiteral("cardDiscountPercent"), settings_.cardDiscountPercent},
        {QStringLiteral("courierCostPerDeliveryKopecks"), money(settings_.courierCostPerDeliveryKopecks)},
        {QStringLiteral("dailyFixedCostKopecks"), money(settings_.dailyFixedCostKopecks)},
        {QStringLiteral("courierIncidentCostKopecks"), money(settings_.courierIncidentCostKopecks)},
        {QStringLiteral("profitTaxPercent"), settings_.profitTaxPercent},
        {QStringLiteral("taxRegime"), settings_.taxRegime},
        {QStringLiteral("vatMode"), settings_.vatMode},
        {QStringLiteral("supplierDelayChancePercent"), settings_.supplierDelayChancePercent},
        {QStringLiteral("courierIncidentChancePercent"), settings_.courierIncidentChancePercent},
        {QStringLiteral("stockDamageChancePercent"), settings_.stockDamageChancePercent},
        {QStringLiteral("seed"), static_cast<double>(settings_.seed)}
    });

    QJsonArray medicines;
    for (const Medicine &item : warehouse_.medicines()) {
        medicines.append(QJsonObject{
            {QStringLiteral("id"), item.id},
            {QStringLiteral("name"), item.name},
            {QStringLiteral("dosage"), item.dosage},
            {QStringLiteral("form"), item.form},
            {QStringLiteral("group"), item.group},
            {QStringLiteral("wholesalePriceKopecks"), money(item.wholesalePriceKopecks)},
            {QStringLiteral("reorderThreshold"), item.reorderThreshold},
            {QStringLiteral("targetStock"), item.targetStock},
            {QStringLiteral("shelfLifeMonths"), item.shelfLifeMonths}
        });
    }
    root.insert(QStringLiteral("medicines"), medicines);

    QJsonArray orders;
    int partialOrders = 0;
    int unfulfilledOrders = 0;
    for (const Order &order : orders_) {
        QJsonArray lines;
        bool partial = false;
        for (const OrderLine &line : order.lines) {
            QJsonArray allocations;
            for (const AllocatedPart &part : line.allocated) {
                allocations.append(QJsonObject{
                    {QStringLiteral("quantity"), part.quantity},
                    {QStringLiteral("unitRetailKopecks"), money(part.unitRetailKopecks)},
                    {QStringLiteral("unitWholesaleKopecks"), money(part.unitWholesaleKopecks)},
                    {QStringLiteral("expiresOn"), part.expiresOn.toString(Qt::ISODate)},
                    {QStringLiteral("markedDown"), part.markedDown}
                });
            }
            const int fulfilled = line.fulfilledQuantity();
            if (fulfilled < line.requestedQuantity) partial = true;
            lines.append(QJsonObject{
                {QStringLiteral("medicineId"), line.medicineId},
                {QStringLiteral("requestedQuantity"), line.requestedQuantity},
                {QStringLiteral("fulfilledQuantity"), fulfilled},
                {QStringLiteral("allocated"), allocations}
            });
        }
        if (order.fulfilledQuantity() == 0) ++unfulfilledOrders;
        else if (partial) ++partialOrders;
        orders.append(QJsonObject{
            {QStringLiteral("id"), order.id},
            {QStringLiteral("placedDay"), order.placedDay},
            {QStringLiteral("deliveryDay"), order.deliveryDay},
            {QStringLiteral("customerId"), order.customerId},
            {QStringLiteral("channel"), channelName(order.channel)},
            {QStringLiteral("surname"), order.surname},
            {QStringLiteral("phone"), order.phone},
            {QStringLiteral("address"), order.address},
            {QStringLiteral("discountCard"), order.discountCard},
            {QStringLiteral("regularCustomer"), order.regularCustomer},
            {QStringLiteral("lines"), lines},
            {QStringLiteral("subtotalKopecks"), money(order.subtotalKopecks)},
            {QStringLiteral("discountPercent"), order.discountPercent},
            {QStringLiteral("discountKopecks"), money(order.discountKopecks)},
            {QStringLiteral("totalKopecks"), money(order.totalKopecks)},
            {QStringLiteral("wholesaleCostKopecks"), money(order.wholesaleCostKopecks)},
            {QStringLiteral("courierId"), order.courierId}
        });
    }
    root.insert(QStringLiteral("orders"), orders);

    QJsonArray days;
    qint64 revenue = 0;
    qint64 soldWholesale = 0;
    qint64 courierCosts = 0;
    qint64 fixedCosts = 0;
    qint64 incidentCosts = 0;
    qint64 damageCosts = 0;
    int incidentCount = 0;
    qint64 taxes = 0;
    qint64 vatOutput = 0;
    qint64 vatInput = 0;
    qint64 vatPayable = 0;
    int deliveredCount = 0;
    int peakDeliveries = 0;
    QVector<int> courierTotals(settings_.couriers, 0);
    for (const DayResult &day : days_) {
        QJsonArray expired;
        for (const ExpiredItem &item : day.expired) {
            expired.append(QJsonObject{
                {QStringLiteral("medicineId"), item.medicineId},
                {QStringLiteral("quantity"), item.quantity},
                {QStringLiteral("lossKopecks"), money(item.lossKopecks)}
            });
        }
        QJsonArray damaged;
        for (const ExpiredItem &item : day.damaged) {
            damaged.append(QJsonObject{
                {QStringLiteral("medicineId"), item.medicineId},
                {QStringLiteral("quantity"), item.quantity},
                {QStringLiteral("lossKopecks"), money(item.lossKopecks)}
            });
        }
        QJsonArray received;
        for (const SupplyRequest &request : day.receivedSupplies) received.append(supplyJson(request));
        QJsonArray requested;
        for (const SupplyRequest &request : day.newSupplyRequests) requested.append(supplyJson(request));
        days.append(QJsonObject{
            {QStringLiteral("day"), day.day},
            {QStringLiteral("date"), day.date.toString(Qt::ISODate)},
            {QStringLiteral("acceptedOrderIds"), intArray(day.acceptedOrderIds)},
            {QStringLiteral("deliveredOrderIds"), intArray(day.deliveredOrderIds)},
            {QStringLiteral("courierLoads"), intArray(day.courierLoads)},
            {QStringLiteral("receivedSupplies"), received},
            {QStringLiteral("newSupplyRequests"), requested},
            {QStringLiteral("expired"), expired},
            {QStringLiteral("damaged"), damaged},
            {QStringLiteral("stock"), stockArray(day.stock)},
            {QStringLiteral("revenueKopecks"), money(day.revenueKopecks)},
            {QStringLiteral("soldWholesaleKopecks"), money(day.soldWholesaleKopecks)},
            {QStringLiteral("writeOffKopecks"), money(day.writeOffKopecks)},
            {QStringLiteral("damageCostKopecks"), money(day.damageCostKopecks)},
            {QStringLiteral("courierCostKopecks"), money(day.courierCostKopecks)},
            {QStringLiteral("courierIncidents"), day.courierIncidents},
            {QStringLiteral("courierIncidentCostKopecks"), money(day.courierIncidentCostKopecks)},
            {QStringLiteral("fixedCostKopecks"), money(day.fixedCostKopecks)},
            {QStringLiteral("vatOutputKopecks"), money(day.vatOutputKopecks)},
            {QStringLiteral("vatInputCreditKopecks"), money(day.vatInputCreditKopecks)},
            {QStringLiteral("vatPayableKopecks"), money(day.vatPayableKopecks)},
            {QStringLiteral("profitTaxKopecks"), money(day.profitTaxKopecks)},
            {QStringLiteral("netProfitKopecks"), money(day.netProfitKopecks)}
        });
        revenue += day.revenueKopecks;
        soldWholesale += day.soldWholesaleKopecks;
        courierCosts += day.courierCostKopecks;
        fixedCosts += day.fixedCostKopecks;
        incidentCosts += day.courierIncidentCostKopecks;
        damageCosts += day.damageCostKopecks;
        incidentCount += day.courierIncidents;
        taxes += day.profitTaxKopecks;
        vatOutput += day.vatOutputKopecks;
        vatInput += day.vatInputCreditKopecks;
        vatPayable += day.vatPayableKopecks;
        deliveredCount += day.deliveredOrderIds.size();
        peakDeliveries = std::max(peakDeliveries, static_cast<int>(day.deliveredOrderIds.size()));
        for (int i = 0; i < day.courierLoads.size(); ++i) courierTotals[i] += day.courierLoads[i];
    }
    root.insert(QStringLiteral("days"), days);
    root.insert(QStringLiteral("currentStock"),
                stockArray(days_.isEmpty() ? warehouse_.stock(settings_.startDate)
                                           : days_.last().stock));
    QJsonArray currentBatches;
    const QDate stockDate = days_.isEmpty() ? settings_.startDate : days_.last().date;
    for (const StockBatch &batch : warehouse_.batches(stockDate)) {
        currentBatches.append(QJsonObject{
            {QStringLiteral("medicineId"), batch.medicineId},
            {QStringLiteral("quantity"), batch.quantity},
            {QStringLiteral("expiresOn"), batch.expiresOn.toString(Qt::ISODate)}
        });
    }
    root.insert(QStringLiteral("currentBatches"), currentBatches);

    QJsonArray requests;
    for (const SupplyRequest &request : warehouse_.supplyRequests()) requests.append(supplyJson(request));
    root.insert(QStringLiteral("supplyRequests"), requests);
    root.insert(QStringLiteral("summary"), QJsonObject{
        {QStringLiteral("revenueKopecks"), money(revenue)},
        {QStringLiteral("soldWholesaleKopecks"), money(soldWholesale)},
        {QStringLiteral("writeOffKopecks"), money(writeOffKopecks())},
        {QStringLiteral("courierCostKopecks"), money(courierCosts)},
        {QStringLiteral("fixedCostKopecks"), money(fixedCosts)},
        {QStringLiteral("damageCostKopecks"), money(damageCosts)},
        {QStringLiteral("courierIncidentCostKopecks"), money(incidentCosts)},
        {QStringLiteral("courierIncidents"), incidentCount},
        {QStringLiteral("profitTaxKopecks"), money(taxes)},
        {QStringLiteral("vatOutputKopecks"), money(vatOutput)},
        {QStringLiteral("vatInputCreditKopecks"), money(vatInput)},
        {QStringLiteral("vatPayableKopecks"), money(vatPayable)},
        {QStringLiteral("netProfitKopecks"), money(netProfitKopecks())},
        {QStringLiteral("deliveredOrders"), deliveredCount},
        {QStringLiteral("partialOrders"), partialOrders},
        {QStringLiteral("unfulfilledOrders"), unfulfilledOrders},
        {QStringLiteral("peakDeliveries"), peakDeliveries},
        {QStringLiteral("minimumCouriers"), minimumCouriers()},
        {QStringLiteral("courierTotals"), intArray(courierTotals)}
    });
    return root;
}

bool SimulationEngine::optimize(OptimizationResult *result, QString *error) const
{
    if (error) error->clear();
    if (!configured_) {
        setError(error, QStringLiteral("Сначала загрузите JSON-конфигурацию"));
        return false;
    }
    if (!result) {
        setError(error, QStringLiteral("Не передана структура результата оптимизации"));
        return false;
    }

    // A finite experimental domain is necessary: guaranteed 7M demand means that
    // an unbounded markup search has no meaningful global maximum.
    OptimizationResult best;
    best.markupFrom = 0;
    best.markupTo = 100;
    best.markupStep = 5;
    best.repetitions = 3;
    bool found = false;
    for (int markup = best.markupFrom; markup <= best.markupTo; markup += best.markupStep) {
        for (int cardDiscount = 0; cardDiscount <= 9; ++cardDiscount) {
            ++best.evaluatedCombinations;
            long double profitSum = 0;
            int peak = 0;
            bool feasible = true;
            for (int repetition = 0; repetition < best.repetitions; ++repetition) {
                QJsonObject candidateJson = sourceJson_;
                candidateJson.insert(QStringLiteral("markupPercent"), markup);
                candidateJson.insert(QStringLiteral("cardDiscountPercent"), cardDiscount);
                candidateJson.insert(QStringLiteral("seed"),
                                     static_cast<double>(settings_.seed + static_cast<quint32>(repetition)));
                SimulationEngine candidate;
                QString candidateError;
                if (!candidate.loadFromJson(QJsonDocument(candidateJson).toJson(), &candidateError) ||
                    !candidate.runAll(&candidateError)) {
                    feasible = false;
                    break;
                }
                profitSum += candidate.netProfitKopecks();
                peak = std::max(peak, candidate.minimumCouriers());
            }
            if (!feasible) continue;
            ++best.feasibleCombinations;
            const qint64 average = static_cast<qint64>(std::llround(
                profitSum / best.repetitions));
            if (!found || average > best.averageNetProfitKopecks ||
                (average == best.averageNetProfitKopecks && peak < best.minimumCouriers)) {
                found = true;
                best.markupPercent = markup;
                best.cardDiscountPercent = cardDiscount;
                best.averageNetProfitKopecks = average;
                best.minimumCouriers = peak;
            }
        }
    }
    if (!found) {
        setError(error, QStringLiteral("Ни один вариант параметров не выполнил норму курьеров "
                                        "при заданном складе"));
        return false;
    }
    *result = best;
    return true;
}

QJsonObject SimulationEngine::optimizationToJson(const OptimizationResult &result)
{
    return {{QStringLiteral("markupPercent"), result.markupPercent},
            {QStringLiteral("cardDiscountPercent"), result.cardDiscountPercent},
            {QStringLiteral("averageNetProfitKopecks"), money(result.averageNetProfitKopecks)},
            {QStringLiteral("minimumCouriers"), result.minimumCouriers},
            {QStringLiteral("evaluatedCombinations"), result.evaluatedCombinations},
            {QStringLiteral("feasibleCombinations"), result.feasibleCombinations},
            {QStringLiteral("repetitions"), result.repetitions},
            {QStringLiteral("markupFrom"), result.markupFrom},
            {QStringLiteral("markupTo"), result.markupTo},
            {QStringLiteral("markupStep"), result.markupStep},
            {QStringLiteral("scope"), QStringLiteral("Лучший результат в конечной области эксперимента, не глобальный максимум")}};
}

} // namespace Pharmacy
