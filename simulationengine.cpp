#include "simulationengine.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QSet>
#include <cmath>
#include <limits>

namespace Pharmacy {
namespace {

bool readInteger(const QJsonObject &object, const char *key, int minimum, int maximum,
                 int *value, QString *error, const QString &place)
{
    const QJsonValue field = object.value(QLatin1String(key));
    if (!field.isDouble() || !std::isfinite(field.toDouble()) ||
        std::floor(field.toDouble()) != field.toDouble() ||
        field.toDouble() < minimum || field.toDouble() > maximum) {
        if (error) *error = QStringLiteral("%1.%2: ожидается целое число от %3 до %4")
                                .arg(place, QLatin1String(key)).arg(minimum).arg(maximum);
        return false;
    }
    *value = static_cast<int>(field.toDouble());
    return true;
}

bool readNumber(const QJsonObject &object, const char *key, double minimum, double maximum,
                double *value, QString *error, const QString &place)
{
    const QJsonValue field = object.value(QLatin1String(key));
    if (!field.isDouble() || !std::isfinite(field.toDouble()) ||
        field.toDouble() < minimum || field.toDouble() > maximum) {
        if (error) *error = QStringLiteral("%1.%2: ожидается число от %3 до %4")
                                .arg(place, QLatin1String(key)).arg(minimum).arg(maximum);
        return false;
    }
    *value = field.toDouble();
    return true;
}

bool readString(const QJsonObject &object, const char *key, QString *value,
                QString *error, const QString &place, bool allowEmpty = false)
{
    const QJsonValue field = object.value(QLatin1String(key));
    if (!field.isString() || (!allowEmpty && field.toString().trimmed().isEmpty())) {
        if (error) *error = QStringLiteral("%1.%2: ожидается непустая строка")
                                .arg(place, QLatin1String(key));
        return false;
    }
    *value = field.toString().trimmed();
    return true;
}

bool readDate(const QJsonObject &object, const char *key, QDate *value,
              QString *error, const QString &place)
{
    QString input;
    if (!readString(object, key, &input, error, place)) return false;
    const QDate date = QDate::fromString(input, Qt::ISODate);
    if (!date.isValid() || date.toString(Qt::ISODate) != input) {
        if (error) *error = QStringLiteral("%1.%2: нужна дата YYYY-MM-DD")
                                .arg(place, QLatin1String(key));
        return false;
    }
    *value = date;
    return true;
}

bool readArray(const QJsonObject &object, const char *key, QJsonArray *value,
               QString *error, const QString &place)
{
    const QJsonValue field = object.value(QLatin1String(key));
    if (!field.isArray()) {
        if (error) *error = QStringLiteral("%1.%2: ожидается массив")
                                .arg(place, QLatin1String(key));
        return false;
    }
    *value = field.toArray();
    return true;
}

} // namespace

void SimulationEngine::setError(QString *error, const QString &message) const
{
    if (error) *error = message;
}

bool SimulationEngine::loadFromJson(const QByteArray &json, QString *error)
{
    if (error) error->clear();
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(json, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        setError(error, QStringLiteral("Некорректный JSON: %1").arg(parseError.errorString()));
        return false;
    }
    const QJsonObject root = document.object();
    const QString top = QStringLiteral("config");
    SimulationSettings settings;
    if (!readInteger(root, "days", 10, 25, &settings.days, error, top) ||
        !readInteger(root, "couriers", 3, 9, &settings.couriers, error, top) ||
        !readDate(root, "startDate", &settings.startDate, error, top) ||
        !readNumber(root, "markupPercent", 0, 1000, &settings.markupPercent, error, top) ||
        !readNumber(root, "cardDiscountPercent", 0, 9, &settings.cardDiscountPercent,
                    error, top)) return false;

    if (root.contains(QStringLiteral("seed"))) {
        const QJsonValue seedValue = root.value(QStringLiteral("seed"));
        const double seed = seedValue.toDouble(-1);
        if (!seedValue.isDouble() || !std::isfinite(seed) || std::floor(seed) != seed ||
            seed < 0 || seed > std::numeric_limits<quint32>::max()) {
            setError(error, QStringLiteral("config.seed: ожидается целое число от 0 до 4294967295"));
            return false;
        }
        settings.seed = static_cast<quint32>(seed);
    }
    // Optional scenario expenses. Zero defaults preserve original assignments.
    int expense = 0;
    if (root.contains(QStringLiteral("courierCostPerDeliveryKopecks"))) {
        if (!readInteger(root, "courierCostPerDeliveryKopecks", 0, 10000000,
                         &expense, error, top)) return false;
        settings.courierCostPerDeliveryKopecks = expense;
    }
    if (root.contains(QStringLiteral("dailyFixedCostKopecks"))) {
        if (!readInteger(root, "dailyFixedCostKopecks", 0, 1000000000,
                         &expense, error, top)) return false;
        settings.dailyFixedCostKopecks = expense;
    }
    if (root.contains(QStringLiteral("courierIncidentCostKopecks"))) {
        if (!readInteger(root, "courierIncidentCostKopecks", 0, 10000000,
                         &expense, error, top)) return false;
        settings.courierIncidentCostKopecks = expense;
    }
    if (root.contains(QStringLiteral("profitTaxPercent")) &&
        !readNumber(root, "profitTaxPercent", 0, 100,
                    &settings.profitTaxPercent, error, top)) return false;
    if (root.contains(QStringLiteral("taxRegime"))) {
        if (!readString(root, "taxRegime", &settings.taxRegime, error, top)) return false;
        const QSet<QString> allowed = {QStringLiteral("scenario"),
            QStringLiteral("usn_income"), QStringLiteral("usn_income_expenses"),
            QStringLiteral("osno")};
        if (!allowed.contains(settings.taxRegime)) {
            setError(error, QStringLiteral("config.taxRegime: неизвестный налоговый режим"));
            return false;
        }
    }
    if (root.contains(QStringLiteral("vatMode"))) {
        if (!readString(root, "vatMode", &settings.vatMode, error, top)) return false;
        const QSet<QString> allowed = {QStringLiteral("none"), QStringLiteral("medicine10"),
            QStringLiteral("standard22"), QStringLiteral("usn5"), QStringLiteral("usn7")};
        if (!allowed.contains(settings.vatMode)) {
            setError(error, QStringLiteral("config.vatMode: неизвестный режим НДС"));
            return false;
        }
    }
    if ((settings.vatMode == QLatin1String("usn5") ||
         settings.vatMode == QLatin1String("usn7")) &&
        settings.taxRegime != QLatin1String("usn_income") &&
        settings.taxRegime != QLatin1String("usn_income_expenses")) {
        setError(error, QStringLiteral("config.vatMode: специальные ставки НДС 5%/7% "
                                       "доступны только для сценария УСН"));
        return false;
    }
    if (root.contains(QStringLiteral("supplierDelayChancePercent")) &&
        !readNumber(root, "supplierDelayChancePercent", 0, 100,
                    &settings.supplierDelayChancePercent, error, top)) return false;
    if (root.contains(QStringLiteral("courierIncidentChancePercent")) &&
        !readNumber(root, "courierIncidentChancePercent", 0, 100,
                    &settings.courierIncidentChancePercent, error, top)) return false;
    if (root.contains(QStringLiteral("stockDamageChancePercent")) &&
        !readNumber(root, "stockDamageChancePercent", 0, 100,
                    &settings.stockDamageChancePercent, error, top)) return false;

    QJsonArray medicineJson;
    if (!readArray(root, "medicines", &medicineJson, error, top)) return false;
    if (medicineJson.size() < 15 || medicineJson.size() > 35) {
        setError(error, QStringLiteral("config.medicines: требуется от 15 до 35 лекарств"));
        return false;
    }

    QVector<Medicine> medicines;
    QHash<int, QVector<StockBatch>> batches;
    QSet<int> medicineIds;
    QSet<QString> medicineKeys;
    for (int i = 0; i < medicineJson.size(); ++i) {
        const QString place = QStringLiteral("medicines[%1]").arg(i);
        if (!medicineJson[i].isObject()) {
            setError(error, place + QStringLiteral(": ожидается объект"));
            return false;
        }
        const QJsonObject object = medicineJson[i].toObject();
        Medicine item;
        int price = 0;
        if (!readInteger(object, "id", 1, 1000000, &item.id, error, place) ||
            !readString(object, "name", &item.name, error, place) ||
            !readString(object, "dosage", &item.dosage, error, place) ||
            !readString(object, "form", &item.form, error, place) ||
            !readString(object, "group", &item.group, error, place) ||
            !readInteger(object, "wholesalePriceKopecks", 1, 1000000000,
                         &price, error, place) ||
            !readInteger(object, "reorderThreshold", 0, 1000000,
                         &item.reorderThreshold, error, place) ||
            !readInteger(object, "targetStock", 0, 1000000,
                         &item.targetStock, error, place)) return false;
        item.wholesalePriceKopecks = price;
        if (item.targetStock < item.reorderThreshold) {
            setError(error, place + QStringLiteral(": targetStock меньше reorderThreshold"));
            return false;
        }
        if (object.contains(QStringLiteral("shelfLifeMonths")) &&
            !readInteger(object, "shelfLifeMonths", 1, 120, &item.shelfLifeMonths,
                         error, place)) return false;
        const QString key = item.name.toCaseFolded() + QLatin1Char('|') +
                            item.dosage.toCaseFolded() + QLatin1Char('|') +
                            item.form.toCaseFolded();
        if (medicineIds.contains(item.id) || medicineKeys.contains(key)) {
            setError(error, place + QStringLiteral(": повторяется ID или сочетание названия, дозировки и формы"));
            return false;
        }
        medicineIds.insert(item.id);
        medicineKeys.insert(key);

        QJsonArray batchJson;
        if (!readArray(object, "batches", &batchJson, error, place)) return false;
        if (batchJson.size() > 100) {
            setError(error, place + QStringLiteral(".batches: не более 100 партий"));
            return false;
        }
        QVector<StockBatch> list;
        for (int j = 0; j < batchJson.size(); ++j) {
            const QString batchPlace = QStringLiteral("%1.batches[%2]").arg(place).arg(j);
            if (!batchJson[j].isObject()) {
                setError(error, batchPlace + QStringLiteral(": ожидается объект"));
                return false;
            }
            const QJsonObject batchObject = batchJson[j].toObject();
            StockBatch batch;
            batch.medicineId = item.id;
            if (!readInteger(batchObject, "quantity", 1, 1000000,
                             &batch.quantity, error, batchPlace) ||
                !readDate(batchObject, "expiresOn", &batch.expiresOn,
                          error, batchPlace)) return false;
            list.push_back(batch);
        }
        medicines.push_back(item);
        batches.insert(item.id, list);
    }

    QJsonArray customerJson;
    if (root.contains(QStringLiteral("customers"))) {
        if (!readArray(root, "customers", &customerJson, error, top)) return false;
    }
    if (customerJson.size() > 1000) {
        setError(error, QStringLiteral("config.customers: не более 1000 покупателей"));
        return false;
    }
    QVector<Customer> customers;
    QSet<int> customerIds;
    QSet<QString> cardNumbers;
    for (int i = 0; i < customerJson.size(); ++i) {
        const QString place = QStringLiteral("customers[%1]").arg(i);
        if (!customerJson[i].isObject()) {
            setError(error, place + QStringLiteral(": ожидается объект"));
            return false;
        }
        const QJsonObject object = customerJson[i].toObject();
        Customer customer;
        if (!readInteger(object, "id", 1, 1000000, &customer.id, error, place) ||
            !readString(object, "surname", &customer.surname, error, place) ||
            !readString(object, "phone", &customer.phone, error, place) ||
            !readString(object, "address", &customer.address, error, place)) return false;
        if (customerIds.contains(customer.id)) {
            setError(error, place + QStringLiteral(": повторяется ID покупателя"));
            return false;
        }
        customerIds.insert(customer.id);
        if (object.contains(QStringLiteral("discountCard")) &&
            !readString(object, "discountCard", &customer.discountCard,
                        error, place, true)) return false;
        if (!customer.discountCard.isEmpty()) {
            if (cardNumbers.contains(customer.discountCard)) {
                setError(error, place + QStringLiteral(": повторяется номер карты"));
                return false;
            }
            cardNumbers.insert(customer.discountCard);
        }
        QJsonArray regularJson;
        if (object.contains(QStringLiteral("regularPurchases")) &&
            !readArray(object, "regularPurchases", &regularJson, error, place)) return false;
        if (regularJson.size() > 35) {
            setError(error, place + QStringLiteral(".regularPurchases: не более 35 записей"));
            return false;
        }
        for (int j = 0; j < regularJson.size(); ++j) {
            const QString regularPlace = QStringLiteral("%1.regularPurchases[%2]").arg(place).arg(j);
            if (!regularJson[j].isObject()) {
                setError(error, regularPlace + QStringLiteral(": ожидается объект"));
                return false;
            }
            const QJsonObject regularObject = regularJson[j].toObject();
            RegularPurchase purchase;
            if (!readInteger(regularObject, "medicineId", 1, 1000000,
                             &purchase.medicineId, error, regularPlace) ||
                !readInteger(regularObject, "quantity", 1, 1000,
                             &purchase.quantity, error, regularPlace) ||
                !readInteger(regularObject, "everyDays", 1, 365,
                             &purchase.everyDays, error, regularPlace) ||
                !readInteger(regularObject, "firstDay", 1, settings.days - 1,
                             &purchase.firstDay, error, regularPlace)) return false;
            if (!medicineIds.contains(purchase.medicineId)) {
                setError(error, regularPlace + QStringLiteral(": неизвестный medicineId"));
                return false;
            }
            customer.regularPurchases.push_back(purchase);
        }
        customers.push_back(customer);
    }

    settings_ = settings;
    initialMedicines_ = medicines;
    initialBatches_ = batches;
    customers_ = customers;
    sourceJson_ = root;
    configured_ = true;
    resetRun();
    return true;
}

void SimulationEngine::resetRun()
{
    warehouse_.reset(initialMedicines_, initialBatches_);
    random_.seed(settings_.seed);
    orders_.clear();
    days_.clear();
    pendingOrderIds_.clear();
    nextDay_ = 1;
    nextOrderId_ = 1;
    failed_ = false;
}

} // namespace Pharmacy
