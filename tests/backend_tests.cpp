#include "simulationengine.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTextStream>
#include <cstdlib>
#include <random>

using namespace Pharmacy;

static void check(bool condition, const QString &message)
{
    if (condition) return;
    QTextStream(stderr) << "FAIL: " << message << Qt::endl;
    std::exit(EXIT_FAILURE);
}

static QJsonObject validConfig(bool withCustomer = false)
{
    QJsonArray medicines;
    for (int id = 1; id <= 15; ++id) {
        medicines.append(QJsonObject{
            {QStringLiteral("id"), id},
            {QStringLiteral("name"), QStringLiteral("Лекарство %1").arg(id)},
            {QStringLiteral("dosage"), QStringLiteral("10 мг")},
            {QStringLiteral("form"), QStringLiteral("таблетки")},
            {QStringLiteral("group"), QStringLiteral("тестовая группа")},
            {QStringLiteral("wholesalePriceKopecks"), 10000},
            {QStringLiteral("reorderThreshold"), 10},
            {QStringLiteral("targetStock"), 100},
            {QStringLiteral("shelfLifeMonths"), 24},
            {QStringLiteral("batches"), QJsonArray{QJsonObject{
                 {QStringLiteral("quantity"), 1000},
                 {QStringLiteral("expiresOn"), QStringLiteral("2028-12-31")}
            }}}
        });
    }
    QJsonArray customers;
    if (withCustomer) {
        customers.append(QJsonObject{
            {QStringLiteral("id"), 1},
            {QStringLiteral("surname"), QStringLiteral("Иванов")},
            {QStringLiteral("phone"), QStringLiteral("+79990000000")},
            {QStringLiteral("address"), QStringLiteral("Москва")},
            {QStringLiteral("discountCard"), QStringLiteral("001")},
            {QStringLiteral("regularPurchases"), QJsonArray{QJsonObject{
                 {QStringLiteral("medicineId"), 1},
                 {QStringLiteral("quantity"), 2},
                 {QStringLiteral("everyDays"), 7},
                 {QStringLiteral("firstDay"), 1}
            }}}
        });
    }
    return {{QStringLiteral("days"), 10},
            {QStringLiteral("couriers"), 3},
            {QStringLiteral("startDate"), QStringLiteral("2026-10-04")},
            {QStringLiteral("markupPercent"), 25},
            {QStringLiteral("cardDiscountPercent"), 5},
            {QStringLiteral("seed"), 12345},
            {QStringLiteral("medicines"), medicines},
            {QStringLiteral("customers"), customers}};
}

static QByteArray asBytes(const QJsonObject &object)
{
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

static void testParsing()
{
    SimulationEngine engine;
    QString error;
    QJsonObject object = validConfig();
    check(engine.loadFromJson(asBytes(object), &error), error);
    object.insert(QStringLiteral("days"), 9);
    check(!engine.loadFromJson(asBytes(object), &error) && error.contains(QStringLiteral("days")),
          QStringLiteral("days=9 должен отклоняться"));
    object = validConfig();
    QJsonArray medicines = object.value(QStringLiteral("medicines")).toArray();
    medicines.removeLast();
    object.insert(QStringLiteral("medicines"), medicines);
    check(!engine.loadFromJson(asBytes(object), &error) && error.contains(QStringLiteral("15")),
          QStringLiteral("K=14 должен отклоняться"));
    object = validConfig(true);
    QJsonArray customers = object.value(QStringLiteral("customers")).toArray();
    QJsonObject buyer = customers.first().toObject();
    QJsonArray regular = buyer.value(QStringLiteral("regularPurchases")).toArray();
    QJsonObject purchase = regular.first().toObject();
    purchase.insert(QStringLiteral("medicineId"), 999);
    regular[0] = purchase;
    buyer.insert(QStringLiteral("regularPurchases"), regular);
    customers[0] = buyer;
    object.insert(QStringLiteral("customers"), customers);
    check(!engine.loadFromJson(asBytes(object), &error) &&
              error.contains(QStringLiteral("medicineId")),
          QStringLiteral("Неизвестное лекарство в графике должно отклоняться"));
}

static void testWarehouse()
{
    Medicine medicine;
    medicine.id = 1;
    medicine.wholesalePriceKopecks = 10000;
    medicine.reorderThreshold = 3;
    medicine.targetStock = 5;
    medicine.shelfLifeMonths = 24;
    QHash<int, QVector<StockBatch>> batches;
    batches.insert(1, {{1, 3, QDate(2026, 10, 20)},
                       {1, 4, QDate(2027, 4, 1)},
                       {1, 2, QDate(2026, 10, 1)}});
    Warehouse warehouse;
    warehouse.reset({medicine}, batches);
    const QVector<ExpiredItem> expired = warehouse.expire(QDate(2026, 10, 4));
    check(expired.size() == 1 && expired[0].quantity == 2 &&
              expired[0].lossKopecks == 20000,
          QStringLiteral("Списание должно учитывать оптовую стоимость"));
    const QVector<AllocatedPart> parts = warehouse.allocate(
        1, 5, QDate(2026, 10, 4), QDate(2026, 10, 5), 25);
    check(parts.size() == 2 && parts[0].quantity == 3 && parts[0].markedDown &&
              parts[0].unitRetailKopecks == 6250 && parts[1].quantity == 2 &&
              !parts[1].markedDown && parts[1].unitRetailKopecks == 12500,
          QStringLiteral("FEFO и уценка по партиям"));
    std::mt19937 random(1);
    const QVector<SupplyRequest> requests = warehouse.requestSupplies(1, random);
    check(requests.size() == 1 && requests[0].quantity == 3 &&
              requests[0].arrivalDay >= 2 && requests[0].arrivalDay <= 4,
          QStringLiteral("Заявка должна пополнять остаток до цели за 1-3 дня"));
    check(warehouse.requestSupplies(1, random).isEmpty(),
          QStringLiteral("Нельзя дублировать товар, уже находящийся в пути"));
    const int arrivalDay = requests[0].arrivalDay;
    const QDate arrivalDate = QDate(2026, 10, 4).addDays(arrivalDay - 1);
    check(warehouse.receive(arrivalDay, arrivalDate).size() == 1 &&
              warehouse.available(1, arrivalDate) == 5,
          QStringLiteral("Поставка должна прийти в заявленный день"));
}

static void testRunAndOptimization()
{
    SimulationEngine engine;
    QString error;
    const QByteArray config = asBytes(validConfig(true));
    check(engine.loadFromJson(config, &error), error);
    check(engine.runAll(&error), error);
    check(engine.days().size() == 10 && engine.isFinished(),
          QStringLiteral("Должны пройти все 10 дней"));
    check(engine.days().first().deliveredOrderIds.isEmpty() &&
              engine.days().last().acceptedOrderIds.isEmpty(),
          QStringLiteral("Границы периода и доставка на следующий день"));
    int peak = 0;
    for (int i = 1; i < engine.days().size(); ++i) {
        const DayResult &day = engine.days()[i];
        const int count = day.deliveredOrderIds.size();
        check(count >= 21 && count <= 45,
              QStringLiteral("Число доставок должно быть между 7M и 15M"));
        for (int load : day.courierLoads) {
            check(load >= 7 && load <= 15,
                  QStringLiteral("Каждый курьер должен выполнить 7-15 доставок"));
        }
        peak = std::max(peak, count);
    }
    check(engine.minimumCouriers() == std::max(3, (peak + 14) / 15),
          QStringLiteral("Минимум курьеров считается по пику"));
    const Order &planned = engine.orders().first();
    check(planned.channel == OrderChannel::Planned && planned.discountPercent == 9 &&
              planned.totalKopecks == 22750 && planned.courierId > 0,
          QStringLiteral("Плановый заказ и предел скидки 9%"));
    qint64 sum = 0;
    for (const DayResult &day : engine.days()) {
        check(day.netProfitKopecks == day.revenueKopecks -
                    day.soldWholesaleKopecks - day.writeOffKopecks,
              QStringLiteral("Формула чистой прибыли за день"));
        sum += day.netProfitKopecks;
    }
    check(sum == engine.netProfitKopecks(), QStringLiteral("Общая чистая прибыль"));
    const QJsonObject result = engine.resultToJson();
    check(result.value(QStringLiteral("days")).toArray().size() == 10 &&
              result.value(QStringLiteral("summary")).toObject()
                  .value(QStringLiteral("netProfitKopecks")).toDouble() == sum,
          QStringLiteral("JSON результата должен соответствовать расчёту"));

    SimulationEngine replay;
    check(replay.loadFromJson(config, &error) && replay.runAll(&error), error);
    check(replay.resultToJson() == result,
          QStringLiteral("Одинаковое зерно должно воспроизводить результат"));

    OptimizationResult optimum;
    check(engine.optimize(&optimum, &error), error);
    check(optimum.cardDiscountPercent == 0 && optimum.evaluatedCombinations == 210 &&
              optimum.feasibleCombinations > 0 && optimum.minimumCouriers >= 3,
          QStringLiteral("Автоматический перебор параметров"));
}

static void testInsufficientStock()
{
    QJsonObject object = validConfig();
    QJsonArray medicines = object.value(QStringLiteral("medicines")).toArray();
    for (int i = 0; i < medicines.size(); ++i) {
        QJsonObject medicine = medicines[i].toObject();
        medicine.insert(QStringLiteral("batches"), QJsonArray());
        medicines[i] = medicine;
    }
    object.insert(QStringLiteral("medicines"), medicines);
    SimulationEngine engine;
    QString error;
    check(engine.loadFromJson(asBytes(object), &error), error);
    check(!engine.runAll(&error) && error.contains(QStringLiteral("недостаточно")),
          QStringLiteral("Пустой склад должен давать явную ошибку"));
}

static void testMarkupAndExpiryBoundary()
{
    QString error;
    QJsonObject lowMarkup = validConfig();
    lowMarkup.insert(QStringLiteral("markupPercent"), 0);
    SimulationEngine busy;
    check(busy.loadFromJson(asBytes(lowMarkup), &error) && busy.runAll(&error), error);
    for (int i = 1; i < busy.days().size(); ++i) {
        check(busy.days()[i].deliveredOrderIds.size() == 45,
              QStringLiteral("При 0% наценки поток равен верхней границе 15M"));
    }
    QJsonObject highMarkup = validConfig();
    highMarkup.insert(QStringLiteral("markupPercent"), 100);
    SimulationEngine quiet;
    check(quiet.loadFromJson(asBytes(highMarkup), &error) && quiet.runAll(&error), error);
    for (int i = 1; i < quiet.days().size(); ++i) {
        check(quiet.days()[i].deliveredOrderIds.size() == 21,
              QStringLiteral("При 100% наценки поток равен нижней границе 7M"));
    }

    QJsonObject config = validConfig(true);
    QJsonArray medicines = config.value(QStringLiteral("medicines")).toArray();
    QJsonObject first = medicines[0].toObject();
    first.insert(QStringLiteral("batches"), QJsonArray{QJsonObject{
        {QStringLiteral("quantity"), 2},
        {QStringLiteral("expiresOn"), QStringLiteral("2026-10-04")}
    }});
    medicines[0] = first;
    config.insert(QStringLiteral("medicines"), medicines);
    SimulationEngine expiry;
    check(expiry.loadFromJson(asBytes(config), &error) && expiry.runAll(&error), error);
    check(expiry.orders().first().channel == OrderChannel::Planned &&
              expiry.orders().first().fulfilledQuantity() == 0,
          QStringLiteral("Нельзя принять к доставке завтра упаковки, годные только сегодня"));
    check(expiry.days()[1].writeOffKopecks == 20000 &&
              expiry.days()[1].netProfitKopecks ==
                  expiry.days()[1].revenueKopecks -
                  expiry.days()[1].soldWholesaleKopecks - 20000,
          QStringLiteral("На следующий день просроченная партия входит в потери и чистую прибыль"));
}

static void testPartialOrder()
{
    QJsonObject config = validConfig(true);
    QJsonArray medicines = config.value(QStringLiteral("medicines")).toArray();
    QJsonObject first = medicines[0].toObject();
    first.insert(QStringLiteral("batches"), QJsonArray{QJsonObject{
        {QStringLiteral("quantity"), 1},
        {QStringLiteral("expiresOn"), QStringLiteral("2027-12-31")}
    }});
    medicines[0] = first;
    config.insert(QStringLiteral("medicines"), medicines);
    SimulationEngine engine;
    QString error;
    check(engine.loadFromJson(asBytes(config), &error) && engine.runAll(&error), error);
    const Order &order = engine.orders().first();
    check(order.channel == OrderChannel::Planned && order.lines.size() == 1 &&
              order.lines[0].requestedQuantity == 2 &&
              order.lines[0].fulfilledQuantity() == 1 && order.courierId > 0,
          QStringLiteral("Частичный заказ должен хранить запрошенное и выданное количество"));
    check(engine.resultToJson().value(QStringLiteral("summary")).toObject()
              .value(QStringLiteral("partialOrders")).toInt() >= 1,
          QStringLiteral("Частичный заказ должен попадать в сводку"));
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    testParsing();
    testWarehouse();
    testRunAndOptimization();
    testInsufficientStock();
    testMarkupAndExpiryBoundary();
    testPartialOrder();
    QTextStream(stdout) << "Все проверки бэкенда прошли." << Qt::endl;
    return EXIT_SUCCESS;
}
