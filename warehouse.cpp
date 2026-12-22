#include "warehouse.h"

#include <algorithm>
#include <cmath>

namespace Pharmacy {

void Warehouse::reset(const QVector<Medicine> &medicines,
                      const QHash<int, QVector<StockBatch>> &batches)
{
    medicines_ = medicines;
    batches_ = batches;
    medicineIndex_.clear();
    supplyRequests_.clear();
    nextSupplyId_ = 1;
    for (int i = 0; i < medicines_.size(); ++i) medicineIndex_.insert(medicines_[i].id, i);
}

const Medicine *Warehouse::medicine(int id) const
{
    const auto it = medicineIndex_.constFind(id);
    return it == medicineIndex_.cend() ? nullptr : &medicines_[it.value()];
}

QVector<ExpiredItem> Warehouse::expire(const QDate &date)
{
    QVector<ExpiredItem> expired;
    for (const Medicine &medicine : medicines_) {
        auto &list = batches_[medicine.id];
        int count = 0;
        for (const StockBatch &batch : list) {
            if (batch.expiresOn < date) count += batch.quantity;
        }
        if (count > 0) {
            expired.push_back({medicine.id, count, count * medicine.wholesalePriceKopecks});
        }
        list.erase(std::remove_if(list.begin(), list.end(), [&date](const StockBatch &batch) {
            return batch.quantity == 0 || batch.expiresOn < date;
        }), list.end());
    }
    return expired;
}

QVector<ExpiredItem> Warehouse::damageRandomStock(std::mt19937 &random,
                                                    double chancePercent)
{
    if (chancePercent <= 0) return {};
    std::bernoulli_distribution incident(chancePercent / 100.0);
    if (!incident(random)) return {};
    QVector<int> candidates;
    for (const Medicine &medicine : medicines_)
        if (available(medicine.id, QDate()) > 0) candidates.push_back(medicine.id);
    if (candidates.isEmpty()) return {};
    std::uniform_int_distribution<int> select(0, candidates.size() - 1);
    const int id = candidates[select(random)];
    auto &batches = batches_[id];
    auto it = std::find_if(batches.begin(), batches.end(), [](const StockBatch &batch) {
        return batch.quantity > 0;
    });
    if (it == batches.end()) return {};
    std::uniform_int_distribution<int> affected(1, std::min(5, it->quantity));
    const int count = affected(random);
    it->quantity -= count;
    const Medicine *medicineInfo = medicine(id);
    const qint64 loss = medicineInfo ? count * medicineInfo->wholesalePriceKopecks : 0;
    batches.erase(std::remove_if(batches.begin(), batches.end(), [](const StockBatch &batch) {
        return batch.quantity == 0;
    }), batches.end());
    return {{id, count, loss}};
}

QVector<SupplyRequest> Warehouse::receive(int day, const QDate &date)
{
    QVector<SupplyRequest> received;
    for (SupplyRequest &request : supplyRequests_) {
        if (request.received || request.arrivalDay > day) continue;
        const Medicine *item = medicine(request.medicineId);
        if (!item) continue;
        batches_[item->id].push_back({item->id, request.quantity,
                                      date.addMonths(item->shelfLifeMonths)});
        request.received = true;
        received.push_back(request);
    }
    return received;
}

QVector<SupplyRequest> Warehouse::requestSupplies(int day, std::mt19937 &random,
                                                  double delayChancePercent)
{
    std::uniform_int_distribution<int> deliveryDays(1, 3);
    std::bernoulli_distribution unexpectedDelay(delayChancePercent / 100.0);
    std::uniform_int_distribution<int> extraDays(1, 3);
    QVector<SupplyRequest> created;
    for (const Medicine &item : medicines_) {
        int incoming = 0;
        for (const SupplyRequest &request : supplyRequests_) {
            if (!request.received && request.medicineId == item.id) incoming += request.quantity;
        }
        const int current = available(item.id, QDate());
        if (current >= item.reorderThreshold) continue;
        const int projected = current + incoming;
        const int quantity = item.targetStock - projected;
        if (quantity <= 0) continue;
        SupplyRequest request;
        request.id = nextSupplyId_++;
        request.medicineId = item.id;
        request.quantity = quantity;
        request.orderedDay = day;
        request.arrivalDay = day + deliveryDays(random);
        if (delayChancePercent > 0 && unexpectedDelay(random)) {
            request.delayed = true;
            request.arrivalDay += extraDays(random);
        }
        supplyRequests_.push_back(request);
        created.push_back(request);
    }
    return created;
}

QVector<AllocatedPart> Warehouse::allocate(int medicineId, int requested,
                                           const QDate &priceDate,
                                           const QDate &deliveryDate,
                                           double markupPercent)
{
    QVector<AllocatedPart> result;
    const Medicine *item = medicine(medicineId);
    if (!item || requested <= 0) return result;

    auto &list = batches_[medicineId];
    std::sort(list.begin(), list.end(), [](const StockBatch &a, const StockBatch &b) {
        return a.expiresOn < b.expiresOn;
    });
    int remaining = requested;
    for (StockBatch &batch : list) {
        if (remaining == 0) break;
        if (batch.quantity == 0 || batch.expiresOn < deliveryDate) continue;
        const int count = std::min(remaining, batch.quantity);
        const bool markdown = batch.expiresOn <= priceDate.addMonths(1);
        const long double factor = (1.0L + markupPercent / 100.0L) *
                                   (markdown ? 0.5L : 1.0L);
        const qint64 retail = static_cast<qint64>(std::llround(item->wholesalePriceKopecks * factor));
        result.push_back({count, retail, item->wholesalePriceKopecks,
                          batch.expiresOn, markdown});
        batch.quantity -= count;
        remaining -= count;
    }
    list.erase(std::remove_if(list.begin(), list.end(), [](const StockBatch &batch) {
        return batch.quantity == 0;
    }), list.end());
    return result;
}

int Warehouse::available(int medicineId, const QDate &deliveryDate) const
{
    int total = 0;
    for (const StockBatch &batch : batches_.value(medicineId)) {
        if (!deliveryDate.isValid() || batch.expiresOn >= deliveryDate) total += batch.quantity;
    }
    return total;
}

int Warehouse::discountedAvailable(int medicineId, const QDate &priceDate,
                                   const QDate &deliveryDate) const
{
    int total = 0;
    for (const StockBatch &batch : batches_.value(medicineId)) {
        if (batch.expiresOn >= deliveryDate && batch.expiresOn <= priceDate.addMonths(1)) {
            total += batch.quantity;
        }
    }
    return total;
}

QVector<StockStatus> Warehouse::stock(const QDate &date) const
{
    QVector<StockStatus> result;
    for (const Medicine &item : medicines_) {
        StockStatus status;
        status.medicineId = item.id;
        for (const StockBatch &batch : batches_.value(item.id)) {
            if (batch.expiresOn < date) continue;
            status.quantity += batch.quantity;
            if (batch.expiresOn <= date.addMonths(1)) {
                status.markedDownQuantity += batch.quantity;
            }
        }
        result.push_back(status);
    }
    return result;
}

QVector<StockBatch> Warehouse::batches(const QDate &date) const
{
    QVector<StockBatch> result;
    for (const Medicine &item : medicines_) {
        for (const StockBatch &batch : batches_.value(item.id)) {
            if (batch.quantity > 0 && batch.expiresOn >= date) result.push_back(batch);
        }
    }
    return result;
}

} // namespace Pharmacy
