#include "simulationengine.h"

#include <QSet>
#include <algorithm>
#include <cmath>

namespace Pharmacy {

void SimulationEngine::allocateAndPrice(Order *order, const QDate &date)
{
    order->subtotalKopecks = 0;
    order->wholesaleCostKopecks = 0;
    for (OrderLine &line : order->lines) {
        line.allocated = warehouse_.allocate(line.medicineId, line.requestedQuantity,
                                             date, date.addDays(1), settings_.markupPercent);
        for (const AllocatedPart &part : line.allocated) {
            order->subtotalKopecks += part.quantity * part.unitRetailKopecks;
            order->wholesaleCostKopecks += part.quantity * part.unitWholesaleKopecks;
        }
    }
    double discount = 0;
    if (!order->discountCard.isEmpty()) {
        discount = settings_.cardDiscountPercent;
    } else if (order->subtotalKopecks > 100000) {
        discount = 3;
    }
    if (order->regularCustomer) discount += 5;
    order->discountPercent = std::min(9.0, discount);
    order->discountKopecks = static_cast<qint64>(std::llround(
        order->subtotalKopecks * order->discountPercent / 100.0L));
    order->totalKopecks = order->subtotalKopecks - order->discountKopecks;
}

Order SimulationEngine::makePlannedOrder(int day, const QDate &date,
                                         const Customer &customer,
                                         const QVector<RegularPurchase> &purchases)
{
    Order order;
    order.id = nextOrderId_++;
    order.placedDay = day;
    order.deliveryDay = day + 1;
    order.customerId = customer.id;
    order.channel = OrderChannel::Planned;
    order.surname = customer.surname;
    order.phone = customer.phone;
    order.address = customer.address;
    order.discountCard = customer.discountCard;
    order.regularCustomer = true;
    QHash<int, int> lineByMedicine;
    for (const RegularPurchase &purchase : purchases) {
        const auto line = lineByMedicine.constFind(purchase.medicineId);
        if (line == lineByMedicine.cend()) {
            lineByMedicine.insert(purchase.medicineId, order.lines.size());
            order.lines.push_back({purchase.medicineId, purchase.quantity, {}});
        } else {
            order.lines[line.value()].requestedQuantity += purchase.quantity;
        }
    }
    allocateAndPrice(&order, date);
    return order;
}

bool SimulationEngine::makeRandomOrder(int day, const QDate &date, Order *order)
{
    Order result;
    result.id = nextOrderId_++;
    result.placedDay = day;
    result.deliveryDay = day + 1;
    std::uniform_int_distribution<int> channelDistribution(0, 2);
    result.channel = static_cast<OrderChannel>(channelDistribution(random_));

    std::uniform_int_distribution<int> chance(0, 99);
    if (!customers_.isEmpty() && chance(random_) < 30) {
        std::uniform_int_distribution<int> customerDistribution(0, customers_.size() - 1);
        const Customer &customer = customers_[customerDistribution(random_)];
        result.customerId = customer.id;
        result.surname = customer.surname;
        result.phone = customer.phone;
        result.address = customer.address;
        result.discountCard = customer.discountCard;
        result.regularCustomer = true;
    } else {
        static const char *surnames[] = {"Иванов", "Петров", "Сидорова", "Смирнов", "Кузнецова"};
        std::uniform_int_distribution<int> surnameDistribution(0, 4);
        std::uniform_int_distribution<int> phoneDistribution(100000000, 999999999);
        std::uniform_int_distribution<int> houseDistribution(1, 150);
        result.surname = QString::fromUtf8(surnames[surnameDistribution(random_)]);
        result.phone = QStringLiteral("+79%1").arg(phoneDistribution(random_));
        result.address = QStringLiteral("Москва, ул. Модельная, д. %1")
                             .arg(houseDistribution(random_));
        if (chance(random_) < 20) {
            result.discountCard = QStringLiteral("G%1").arg(phoneDistribution(random_));
        }
    }

    std::uniform_int_distribution<int> lineCountDistribution(1, 3);
    std::uniform_int_distribution<int> quantityDistribution(1, 4);
    const int lineCount = lineCountDistribution(random_);
    QSet<int> selected;
    for (int lineNumber = 0; lineNumber < lineCount; ++lineNumber) {
        QVector<double> weights;
        weights.reserve(initialMedicines_.size());
        for (const Medicine &item : initialMedicines_) {
            if (selected.contains(item.id)) {
                weights.push_back(0);
                continue;
            }
            const int reduced = warehouse_.discountedAvailable(item.id, date, date.addDays(1));
            // Demand exists even when this medicine is out of stock.
            weights.push_back(reduced > 0 ? 3.0 : 1.0);
        }
        bool any = false;
        for (double weight : weights) any = any || weight > 0;
        if (!any) break;
        std::discrete_distribution<int> choice(weights.begin(), weights.end());
        const Medicine &item = initialMedicines_[choice(random_)];
        selected.insert(item.id);
        result.lines.push_back({item.id, quantityDistribution(random_), {}});
    }
    if (result.lines.isEmpty()) return false;
    allocateAndPrice(&result, date);
    *order = result;
    return true;
}

bool SimulationEngine::stepDay(QString *error)
{
    if (error) error->clear();
    if (!configured_) {
        setError(error, QStringLiteral("Сначала загрузите JSON-конфигурацию"));
        return false;
    }
    if (failed_) {
        setError(error, QStringLiteral("Сценарий остановлен из-за ошибки; загрузите конфигурацию заново"));
        return false;
    }
    if (isFinished()) {
        setError(error, QStringLiteral("Период моделирования уже завершён"));
        return false;
    }

    // A failed day must not expose orders or stock changes that were never committed.
    const SimulationEngine beforeDay = *this;

    const int dayNumber = nextDay_;
    const QDate date = settings_.startDate.addDays(dayNumber - 1);
    DayResult day;
    day.day = dayNumber;
    day.date = date;
    day.courierLoads.fill(0, settings_.couriers);
    day.expired = warehouse_.expire(date);
    for (const ExpiredItem &item : day.expired) day.writeOffKopecks += item.lossKopecks;
    day.receivedSupplies = warehouse_.receive(dayNumber, date);
    day.damaged = warehouse_.damageRandomStock(random_, settings_.stockDamageChancePercent);
    for (const ExpiredItem &item : day.damaged) {
        day.damageCostKopecks += item.lossKopecks;
        day.writeOffKopecks += item.lossKopecks;
    }

    // Orders accepted yesterday are delivered today. Revenue is recognized on delivery.
    for (int i = 0; i < pendingOrderIds_.size(); ++i) {
        const int orderId = pendingOrderIds_[i];
        Order &order = orders_[orderId - 1];
        const int courier = i % settings_.couriers;
        order.courierId = courier + 1;
        ++day.courierLoads[courier];
        day.deliveredOrderIds.push_back(orderId);
        day.revenueKopecks += order.totalKopecks;
        day.soldWholesaleKopecks += order.wholesaleCostKopecks;
    }
    pendingOrderIds_.clear();

    if (settings_.courierIncidentChancePercent > 0) {
        std::bernoulli_distribution incident(settings_.courierIncidentChancePercent / 100.0);
        for (int i = 0; i < day.deliveredOrderIds.size(); ++i)
            if (incident(random_)) ++day.courierIncidents;
        day.courierIncidentCostKopecks = static_cast<qint64>(day.courierIncidents) *
                                        settings_.courierIncidentCostKopecks;
    }

    if (dayNumber < settings_.days) {
        for (const Customer &customer : customers_) {
            QVector<RegularPurchase> duePurchases;
            for (const RegularPurchase &purchase : customer.regularPurchases) {
                if (dayNumber < purchase.firstDay ||
                    (dayNumber - purchase.firstDay) % purchase.everyDays != 0) continue;
                duePurchases.push_back(purchase);
            }
            if (duePurchases.isEmpty()) continue;
            Order order = makePlannedOrder(dayNumber, date, customer, duePurchases);
            day.acceptedOrderIds.push_back(order.id);
            if (order.fulfilledQuantity() > 0) pendingOrderIds_.push_back(order.id);
            orders_.push_back(order);
        }
        const int maximum = 15 * settings_.couriers;
        if (pendingOrderIds_.size() > maximum) {
            setError(error, QStringLiteral("День %1: плановых доставок больше %2; курьеры не справятся")
                            .arg(dayNumber + 1).arg(maximum));
            *this = beforeDay;
            failed_ = true;
            return false;
        }

        // Each extra delivery is a Bernoulli trial. Markup changes its probability,
        // while the fixed 7M base keeps every courier within the required workload.
        const double probability = std::max(0.0, std::min(1.0,
                                                   1.0 - settings_.markupPercent / 100.0));
        std::binomial_distribution<int> extraOrders(8 * settings_.couriers, probability);
        const int desired = std::max(static_cast<int>(pendingOrderIds_.size()),
                                     7 * settings_.couriers + extraOrders(random_));
        int generatedOrders = 0;
        const int attemptLimit = std::max(1000, desired * 100);
        while (pendingOrderIds_.size() < desired) {
            bool stockAvailable = false;
            for (const Medicine &item : initialMedicines_) {
                if (warehouse_.available(item.id, date.addDays(1)) > 0) {
                    stockAvailable = true;
                    break;
                }
            }
            if (!stockAvailable || generatedOrders >= attemptLimit) {
                setError(error, QStringLiteral("День %1: на складе недостаточно пригодных лекарств "
                                               "для нормы %2 доставок")
                                .arg(dayNumber + 1).arg(desired));
                *this = beforeDay;
                failed_ = true;
                return false;
            }
            ++generatedOrders;
            Order order;
            if (!makeRandomOrder(dayNumber, date, &order)) {
                setError(error, QStringLiteral("День %1: на складе недостаточно пригодных лекарств "
                                               "для нормы %2 доставок")
                                .arg(dayNumber + 1).arg(desired));
                *this = beforeDay;
                failed_ = true;
                return false;
            }
            day.acceptedOrderIds.push_back(order.id);
            if (order.fulfilledQuantity() > 0) pendingOrderIds_.push_back(order.id);
            orders_.push_back(order);
        }
    }

    day.newSupplyRequests = warehouse_.requestSupplies(dayNumber, random_,
                                                       settings_.supplierDelayChancePercent);

    day.courierCostKopecks = static_cast<qint64>(day.deliveredOrderIds.size()) *
                             settings_.courierCostPerDeliveryKopecks;
    day.fixedCostKopecks = settings_.dailyFixedCostKopecks;
    const qint64 operatingProfit = day.revenueKopecks - day.soldWholesaleKopecks -
                                    day.writeOffKopecks - day.courierCostKopecks -
                                    day.fixedCostKopecks - day.courierIncidentCostKopecks;
    // Educational Russian tax profiles. Prices are treated as VAT-inclusive.
    // This allocates input VAT to sold goods and excludes real invoice/payment timing.
    double vatRate = 0;
    if (settings_.vatMode == QLatin1String("medicine10")) vatRate = 10;
    if (settings_.vatMode == QLatin1String("standard22")) vatRate = 22;
    if (settings_.vatMode == QLatin1String("usn5")) vatRate = 5;
    if (settings_.vatMode == QLatin1String("usn7")) vatRate = 7;
    if (vatRate > 0) {
        day.vatOutputKopecks = static_cast<qint64>(std::llround(
            day.revenueKopecks * (vatRate / (100.0L + vatRate))));
        if (settings_.vatMode == QLatin1String("medicine10") ||
            settings_.vatMode == QLatin1String("standard22")) {
            // Assumption: purchased medicine prices contain 10% input VAT.
            day.vatInputCreditKopecks = static_cast<qint64>(std::llround(
                day.soldWholesaleKopecks * (10.0L / 110.0L)));
        }
        day.vatPayableKopecks = std::max<qint64>(0,
            day.vatOutputKopecks - day.vatInputCreditKopecks);
    }
    const qint64 profitAfterVat = operatingProfit - day.vatPayableKopecks;
    double incomeRate = settings_.profitTaxPercent;
    qint64 taxBase = std::max<qint64>(0, profitAfterVat);
    if (settings_.taxRegime == QLatin1String("usn_income")) {
        incomeRate = 6;
        taxBase = std::max<qint64>(0, day.revenueKopecks - day.vatOutputKopecks);
    } else if (settings_.taxRegime == QLatin1String("usn_income_expenses")) {
        incomeRate = 15;
    } else if (settings_.taxRegime == QLatin1String("osno")) {
        incomeRate = 25;
    }
    day.profitTaxKopecks = static_cast<qint64>(std::llround(
        taxBase * (incomeRate / 100.0L)));
    day.netProfitKopecks = profitAfterVat - day.profitTaxKopecks;
    day.stock = warehouse_.stock(date);
    days_.push_back(day);
    ++nextDay_;
    return true;
}

bool SimulationEngine::runAll(QString *error)
{
    if (error) error->clear();
    if (!configured_) {
        setError(error, QStringLiteral("Сначала загрузите JSON-конфигурацию"));
        return false;
    }
    while (!isFinished()) {
        if (!stepDay(error)) return false;
    }
    return true;
}

int SimulationEngine::minimumCouriers() const
{
    int peak = 0;
    for (const DayResult &day : days_) {
        peak = std::max(peak, static_cast<int>(day.deliveredOrderIds.size()));
    }
    return peak == 0 ? 0 : std::max(3, (peak + 14) / 15);
}

qint64 SimulationEngine::netProfitKopecks() const
{
    qint64 total = 0;
    for (const DayResult &day : days_) total += day.netProfitKopecks;
    return total;
}

qint64 SimulationEngine::writeOffKopecks() const
{
    qint64 total = 0;
    for (const DayResult &day : days_) total += day.writeOffKopecks;
    return total;
}

} // namespace Pharmacy
