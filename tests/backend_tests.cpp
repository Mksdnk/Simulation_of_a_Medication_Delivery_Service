#include "simulationengine.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTextStream>
#include <algorithm>
#include <cmath>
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

static void testReorderWithStockBelowThresholdAndGoodsInTransit()
{
    Medicine item;
    item.id = 1;
    item.wholesalePriceKopecks = 10000;
    item.reorderThreshold = 3;
    item.targetStock = 5;
    Warehouse warehouse;
    warehouse.reset({item}, {{1, {{1, 2, QDate(2027, 1, 1)}}}});
    std::mt19937 random(7);
    const QVector<SupplyRequest> first = warehouse.requestSupplies(1, random);
    check(first.size() == 1 && first[0].quantity == 3,
          QStringLiteral("При остатке 2 сначала заказываются 3 упаковки"));
    warehouse.allocate(1, 2, QDate(2026, 10, 4), QDate(2026, 10, 5), 25);
    check(warehouse.available(1, QDate(2026, 10, 5)) == 0,
          QStringLiteral("Текущий остаток должен стать нулевым"));
    const QVector<SupplyRequest> second = warehouse.requestSupplies(2, random);
    check(second.size() == 1 && second[0].quantity == 2,
          QStringLiteral("При остатке 0 и трёх упаковках в пути нужна заявка ещё на 2"));
    check(warehouse.requestSupplies(2, random).isEmpty(),
          QStringLiteral("После заявки до цели повторная заявка не нужна"));
}

static void testRandomDemandForUnavailableMedicine()
{
    QJsonObject config = validConfig();
    QJsonArray medicines = config.value(QStringLiteral("medicines")).toArray();
    for (int i = 0; i < 5; ++i) {
        QJsonObject medicine = medicines[i].toObject();
        medicine.insert(QStringLiteral("batches"), QJsonArray());
        medicines[i] = medicine;
    }
    config.insert(QStringLiteral("medicines"), medicines);
    SimulationEngine engine;
    QString error;
    check(engine.loadFromJson(asBytes(config), &error) && engine.runAll(&error), error);
    bool missingLine = false;
    bool entirelyUnfulfilled = false;
    for (const Order &order : engine.orders()) {
        if (order.channel == OrderChannel::Planned) continue;
        for (const OrderLine &line : order.lines) {
            if (line.medicineId <= 5 && line.requestedQuantity > 0 &&
                line.fulfilledQuantity() == 0) missingLine = true;
        }
        if (order.fulfilledQuantity() == 0) {
            entirelyUnfulfilled = true;
            check(order.courierId == 0,
                  QStringLiteral("Пустой заказ не должен назначаться курьеру"));
        }
    }
    check(missingLine && entirelyUnfulfilled,
          QStringLiteral("Случайный спрос на отсутствующие лекарства должен сохраняться"));
    for (int day = 1; day < engine.days().size(); ++day) {
        for (int load : engine.days()[day].courierLoads) {
            check(load >= 7 && load <= 15,
                  QStringLiteral("Невыполненный спрос не должен нарушать норму доставок"));
        }
    }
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
    check(engine.resultToJson() == result,
          QStringLiteral("Подбор параметров не должен менять текущий запуск"));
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
    check(engine.resultToJson().value(QStringLiteral("failed")).toBool() &&
              engine.nextDay() == 1 && engine.days().isEmpty() && engine.orders().isEmpty(),
          QStringLiteral("После ошибки день не должен оставлять частичные результаты"));
}

static void testPlannedPurchasesAsOneOrder()
{
    QJsonObject config = validConfig(true);
    QJsonArray customers = config.value(QStringLiteral("customers")).toArray();
    QJsonObject customer = customers[0].toObject();
    QJsonArray purchases = customer.value(QStringLiteral("regularPurchases")).toArray();
    purchases.append(QJsonObject{{QStringLiteral("medicineId"), 2},
                                 {QStringLiteral("quantity"), 3},
                                 {QStringLiteral("everyDays"), 7},
                                 {QStringLiteral("firstDay"), 1}});
    purchases.append(QJsonObject{{QStringLiteral("medicineId"), 1},
                                 {QStringLiteral("quantity"), 1},
                                 {QStringLiteral("everyDays"), 7},
                                 {QStringLiteral("firstDay"), 1}});
    customer.insert(QStringLiteral("regularPurchases"), purchases);
    customers[0] = customer;
    config.insert(QStringLiteral("customers"), customers);

    SimulationEngine engine;
    QString error;
    check(engine.loadFromJson(asBytes(config), &error) && engine.stepDay(&error), error);
    int plannedCount = 0;
    for (const Order &order : engine.orders()) {
        if (order.channel != OrderChannel::Planned) continue;
        ++plannedCount;
        check(order.lines.size() == 2 &&
                  order.lines[0].requestedQuantity == 3 &&
                  order.lines[1].requestedQuantity == 3 &&
                  order.discountPercent == 9,
              QStringLiteral("Покупки одного клиента объединяются в один заказ"));
    }
    check(plannedCount == 1, QStringLiteral("Один покупатель получает одну плановую доставку в день"));
}

static void testFailedDayRestoresStock()
{
    QJsonObject config = validConfig();
    QJsonArray medicines = config.value(QStringLiteral("medicines")).toArray();
    for (int i = 0; i < medicines.size(); ++i) {
        QJsonObject medicine = medicines[i].toObject();
        medicine.insert(QStringLiteral("batches"), QJsonArray{QJsonObject{
            {QStringLiteral("quantity"), 1},
            {QStringLiteral("expiresOn"), QStringLiteral("2028-12-31")}
        }});
        medicines[i] = medicine;
    }
    config.insert(QStringLiteral("medicines"), medicines);
    SimulationEngine engine;
    QString error;
    check(engine.loadFromJson(asBytes(config), &error), error);
    const QJsonArray before = engine.resultToJson().value(QStringLiteral("currentStock")).toArray();
    check(!engine.stepDay(&error) && error.contains(QStringLiteral("недостаточно")),
          QStringLiteral("Остатка 15 упаковок недостаточно для 21 доставки"));
    const QJsonObject after = engine.resultToJson();
    check(after.value(QStringLiteral("currentStock")).toArray() == before &&
              after.value(QStringLiteral("orders")).toArray().isEmpty() &&
              after.value(QStringLiteral("days")).toArray().isEmpty() &&
              after.value(QStringLiteral("failed")).toBool(),
          QStringLiteral("Неуспешный шаг обязан восстановить запас и список заказов"));
}

static void testTooManyPlannedDeliveries()
{
    QJsonObject config = validConfig();
    QJsonArray customers;
    for (int id = 1; id <= 46; ++id) {
        customers.append(QJsonObject{
            {QStringLiteral("id"), id},
            {QStringLiteral("surname"), QStringLiteral("Покупатель %1").arg(id)},
            {QStringLiteral("phone"), QStringLiteral("+7999%1").arg(id)},
            {QStringLiteral("address"), QStringLiteral("Москва")},
            {QStringLiteral("regularPurchases"), QJsonArray{QJsonObject{
                {QStringLiteral("medicineId"), 1},
                {QStringLiteral("quantity"), 1},
                {QStringLiteral("everyDays"), 7},
                {QStringLiteral("firstDay"), 1}
            }}}
        });
    }
    config.insert(QStringLiteral("customers"), customers);
    SimulationEngine engine;
    QString error;
    check(engine.loadFromJson(asBytes(config), &error), error);
    const QJsonArray initialStock = engine.resultToJson()
                                        .value(QStringLiteral("currentStock")).toArray();
    check(!engine.stepDay(&error) && error.contains(QStringLiteral("плановых доставок")),
          QStringLiteral("46 плановых доставок превышают предел трёх курьеров"));
    const QJsonObject state = engine.resultToJson();
    check(state.value(QStringLiteral("currentStock")).toArray() == initialStock &&
              state.value(QStringLiteral("orders")).toArray().isEmpty() &&
              state.value(QStringLiteral("failed")).toBool(),
          QStringLiteral("При превышении плана склад и заказы тоже откатываются"));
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

static void testDocumentedExample()
{
    const QString path = QFileInfo(QString::fromUtf8(__FILE__)).absoluteDir()
                             .filePath(QStringLiteral("../examples/sample_config.json"));
    QFile file(path);
    check(file.open(QIODevice::ReadOnly),
          QStringLiteral("Документированный пример JSON должен существовать"));
    SimulationEngine engine;
    QString error;
    check(engine.loadFromJson(file.readAll(), &error), error);
    const QJsonObject initial = engine.resultToJson();
    check(initial.value(QStringLiteral("currentStock")).toArray().size() == 15 &&
              initial.value(QStringLiteral("currentBatches")).toArray().size() == 15,
          QStringLiteral("Пример должен давать 15 лекарств и показывать их партии"));
    check(engine.stepDay(&error) && engine.nextDay() == 2 &&
              engine.days().first().deliveredOrderIds.isEmpty(),
          QStringLiteral("Фронтенд должен иметь возможность пройти первый день отдельно"));
    check(engine.runAll(&error) && engine.isFinished(), error);
}

static void testLargeMoneyKeepsKopecks()
{
    QJsonObject config = validConfig();
    QJsonArray medicines = config.value(QStringLiteral("medicines")).toArray();
    QJsonObject first = medicines[0].toObject();
    first.insert(QStringLiteral("wholesalePriceKopecks"), 999999999);
    QJsonArray batches = first.value(QStringLiteral("batches")).toArray();
    for (int i = 0; i < 10; ++i) {
        batches.append(QJsonObject{{QStringLiteral("quantity"), 1000000},
                                   {QStringLiteral("expiresOn"), QStringLiteral("2026-10-01")}});
    }
    batches.append(QJsonObject{{QStringLiteral("quantity"), 1},
                               {QStringLiteral("expiresOn"), QStringLiteral("2026-10-01")}});
    first.insert(QStringLiteral("batches"), batches);
    medicines[0] = first;
    config.insert(QStringLiteral("medicines"), medicines);
    SimulationEngine engine;
    QString error;
    check(engine.loadFromJson(asBytes(config), &error) && engine.stepDay(&error), error);
    const qint64 expected = qint64(10000001) * 999999999;
    check(engine.writeOffKopecks() == expected,
          QStringLiteral("Стоимость большого списания должна считаться в целых копейках"));
    const QByteArray exported = QJsonDocument(engine.resultToJson()).toJson(QJsonDocument::Compact);
    const QJsonObject parsed = QJsonDocument::fromJson(exported).object();
    check(parsed.value(QStringLiteral("summary")).toObject()
              .value(QStringLiteral("writeOffKopecks")).toInteger() == expected,
          QStringLiteral("JSON должен сохранять большие целые суммы без округления"));
}

static void testMaximumConfiguration()
{
    QJsonObject config = validConfig();
    config.insert(QStringLiteral("days"), 25);
    config.insert(QStringLiteral("couriers"), 9);
    QJsonArray medicines = config.value(QStringLiteral("medicines")).toArray();
    for (int id = 1; id <= 35; ++id) {
        QJsonObject medicine = medicines[(id - 1) % 15].toObject();
        medicine.insert(QStringLiteral("id"), id);
        medicine.insert(QStringLiteral("name"), QStringLiteral("Лекарство %1").arg(id));
        medicine.insert(QStringLiteral("batches"), QJsonArray{QJsonObject{
            {QStringLiteral("quantity"), 100000},
            {QStringLiteral("expiresOn"), QStringLiteral("2028-12-31")}
        }});
        if (id <= 15) medicines[id - 1] = medicine;
        else medicines.append(medicine);
    }
    config.insert(QStringLiteral("medicines"), medicines);
    SimulationEngine engine;
    QString error;
    check(engine.loadFromJson(asBytes(config), &error) && engine.runAll(&error), error);
    check(engine.days().size() == 25 && engine.warehouse().medicines().size() == 35,
          QStringLiteral("Максимальные N, M, K должны поддерживаться"));
    for (int day = 1; day < engine.days().size(); ++day) {
        for (int load : engine.days()[day].courierLoads) {
            check(load >= 7 && load <= 15,
                  QStringLiteral("В большой модели курьерская нагрузка остаётся допустимой"));
        }
    }
}

static void testScenarioExpenses()
{
    QJsonObject config = validConfig();
    config.insert(QStringLiteral("courierCostPerDeliveryKopecks"), 12000);
    config.insert(QStringLiteral("dailyFixedCostKopecks"), 40000);
    config.insert(QStringLiteral("profitTaxPercent"), 10);
    SimulationEngine engine;
    QString error;
    check(engine.loadFromJson(asBytes(config), &error) && engine.runAll(&error), error);
    qint64 cost = 0;
    for (const DayResult &day : engine.days()) {
        const qint64 courier = static_cast<qint64>(day.deliveredOrderIds.size()) * 12000;
        const qint64 beforeTax = day.revenueKopecks - day.soldWholesaleKopecks -
                                 day.writeOffKopecks - courier - 40000;
        const qint64 tax = static_cast<qint64>(std::llround(
            std::max<qint64>(0, beforeTax) * 0.1L));
        check(day.courierCostKopecks == courier && day.fixedCostKopecks == 40000 &&
              day.profitTaxKopecks == tax && day.netProfitKopecks == beforeTax - tax,
              QStringLiteral("Операционные расходы и налог"));
        cost += courier;
    }
    const QJsonObject summary = engine.resultToJson().value(QStringLiteral("summary")).toObject();
    check(summary.value(QStringLiteral("courierCostKopecks")).toInteger() == cost,
          QStringLiteral("Сумма расходов на доставку в JSON"));
    QJsonObject invalid = config;
    invalid.insert(QStringLiteral("profitTaxPercent"), 101);
    check(!engine.loadFromJson(asBytes(invalid), &error),
          QStringLiteral("Неверная ставка не должна приниматься"));
}

static void testSupplierDisruption()
{
    Warehouse warehouse;
    Medicine medicine;
    medicine.id = 1;
    medicine.wholesalePriceKopecks = 10000;
    medicine.reorderThreshold = 20;
    medicine.targetStock = 100;
    warehouse.reset({medicine}, {});
    std::mt19937 random(12345);
    const QVector<SupplyRequest> requests = warehouse.requestSupplies(1, random, 100);
    check(requests.size() == 1 && requests[0].quantity == 100 && requests[0].delayed &&
          requests[0].arrivalDay >= 3 && requests[0].arrivalDay <= 7,
          QStringLiteral("При 100% вероятности поставщик всегда задерживает заявку"));
}

static void testRussianTaxProfiles()
{
    QString error;
    QJsonObject config = validConfig();
    config.insert(QStringLiteral("taxRegime"), QStringLiteral("usn_income"));
    config.insert(QStringLiteral("vatMode"), QStringLiteral("usn5"));
    SimulationEngine usn;
    check(usn.loadFromJson(asBytes(config), &error) && usn.runAll(&error), error);
    for (const DayResult &day : usn.days()) {
        const qint64 outputVat = static_cast<qint64>(std::llround(
            day.revenueKopecks * (5.0L / 105.0L)));
        const qint64 usnTax = static_cast<qint64>(std::llround(
            (day.revenueKopecks - outputVat) * 0.06L));
        check(day.vatOutputKopecks == outputVat && day.vatInputCreditKopecks == 0 &&
              day.vatPayableKopecks == outputVat && day.profitTaxKopecks == usnTax,
              QStringLiteral("УСН 6% с НДС 5% без входящего вычета"));
    }

    config.insert(QStringLiteral("taxRegime"), QStringLiteral("osno"));
    config.insert(QStringLiteral("vatMode"), QStringLiteral("medicine10"));
    SimulationEngine osno;
    check(osno.loadFromJson(asBytes(config), &error) && osno.runAll(&error), error);
    for (const DayResult &day : osno.days()) {
        const qint64 vatOutput = static_cast<qint64>(std::llround(
            day.revenueKopecks * (10.0L / 110.0L)));
        const qint64 vatInput = static_cast<qint64>(std::llround(
            day.soldWholesaleKopecks * (10.0L / 110.0L)));
        const qint64 vatDue = std::max<qint64>(0, vatOutput - vatInput);
        const qint64 beforeTax = day.revenueKopecks - day.soldWholesaleKopecks -
                                 day.writeOffKopecks - vatDue;
        const qint64 expected = static_cast<qint64>(std::llround(
            std::max<qint64>(0, beforeTax) * 0.25L));
        check(day.vatOutputKopecks == vatOutput &&
              day.vatInputCreditKopecks == vatInput &&
              day.vatPayableKopecks == vatDue && day.profitTaxKopecks == expected,
              QStringLiteral("ОСНО 25% и оценочный НДС 10% на лекарства"));
    }

    config.insert(QStringLiteral("taxRegime"), QStringLiteral("unknown"));
    check(!osno.loadFromJson(asBytes(config), &error) && error.contains(QStringLiteral("taxRegime")),
          QStringLiteral("Запрет неизвестного налогового режима"));
    config.insert(QStringLiteral("taxRegime"), QStringLiteral("osno"));
    config.insert(QStringLiteral("vatMode"), QStringLiteral("usn7"));
    check(!osno.loadFromJson(asBytes(config), &error) && error.contains(QStringLiteral("vatMode")),
          QStringLiteral("Специальные ставки НДС УСН запрещены для ОСНО"));
}

static void testUnexpectedProblems()
{
    Warehouse warehouse;
    Medicine medicine;
    medicine.id = 1;
    medicine.wholesalePriceKopecks = 17000;
    QHash<int, QVector<StockBatch>> initial;
    initial.insert(1, {StockBatch{1, 40, QDate(2028, 1, 1)}});
    warehouse.reset({medicine}, initial);
    std::mt19937 random(123);
    const auto damaged = warehouse.damageRandomStock(random, 100);
    check(damaged.size() == 1 && damaged[0].quantity >= 1 && damaged[0].quantity <= 5 &&
          damaged[0].lossKopecks == damaged[0].quantity * 17000 &&
          warehouse.available(1, QDate()) == 40 - damaged[0].quantity,
          QStringLiteral("Порча склада уменьшает запас и формирует материальную потерю"));

    QJsonObject config = validConfig();
    config.insert(QStringLiteral("courierIncidentChancePercent"), 100);
    config.insert(QStringLiteral("courierIncidentCostKopecks"), 30000);
    SimulationEngine engine;
    QString error;
    check(engine.loadFromJson(asBytes(config), &error) && engine.runAll(&error), error);
    for (const DayResult &day : engine.days()) {
        check(day.courierIncidents == day.deliveredOrderIds.size() &&
              day.courierIncidentCostKopecks ==
                  static_cast<qint64>(day.courierIncidents) * 30000,
              QStringLiteral("Проблема курьера при 100% вероятности увеличивает расходы"));
    }
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    testParsing();
    testWarehouse();
    testReorderWithStockBelowThresholdAndGoodsInTransit();
    testRandomDemandForUnavailableMedicine();
    testRunAndOptimization();
    testInsufficientStock();
    testPlannedPurchasesAsOneOrder();
    testFailedDayRestoresStock();
    testTooManyPlannedDeliveries();
    testMarkupAndExpiryBoundary();
    testPartialOrder();
    testDocumentedExample();
    testLargeMoneyKeepsKopecks();
    testMaximumConfiguration();
    testScenarioExpenses();
    testSupplierDisruption();
    testRussianTaxProfiles();
    testUnexpectedProblems();
    QTextStream(stdout) << "Все проверки бэкенда прошли." << Qt::endl;
    return EXIT_SUCCESS;
}
