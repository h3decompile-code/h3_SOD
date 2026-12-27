// The built-in option groups SoD_SP and HD Mod (builtin_options.h).
#include "h3/mod/builtin_options.h"

#include <map>

#include "h3/content/text.h"
#include "h3/mod/mod_json.h"
#include "h3/mod/mod_store.h"
#include "h3/mod/our_mod.h"
#include "h3/mod/sodsp_state.h"

namespace h3::mod {

namespace {

using S = Options::SodSp;
using H = Options::Hd;

BuiltinRow SodSpRow(const char* key, bool S::*field, bool shipped, bool midGame, const char* section,
                    const char* labelEn, const char* hintEn, const char* labelRu, const char* hintRu,
                    bool advanced = false) {
    BuiltinRow r;
    r.group = kSodSpGroupId;
    r.key = key;
    r.sodsp = field;
    r.shipped = shipped;
    r.midGame = midGame;
    r.advanced = advanced;
    r.section = section;
    r.labelEn = labelEn, r.hintEn = hintEn, r.labelRu = labelRu, r.hintRu = hintRu;
    return r;
}

// A text colour of SoD_SP.ini [color]: free to change at any time, its default is the shipped one.
BuiltinRow SodSpColorRow(const char* key, std::string S::*field, const char* shipped, const char* section,
                         const char* labelEn, const char* hintEn, const char* labelRu, const char* hintRu) {
    BuiltinRow r;
    r.group = kSodSpGroupId;
    r.key = key;
    r.color = field;
    r.shippedColor = shipped;
    r.midGame = true;
    r.advanced = true;
    r.section = section;
    r.labelEn = labelEn, r.hintEn = hintEn, r.labelRu = labelRu, r.hintRu = hintRu;
    return r;
}

BuiltinRow HdRow(const char* key, bool H::*field, bool shipped, bool midGame, const char* section, const char* labelEn,
                 const char* hintEn, const char* labelRu, const char* hintRu, bool advanced = false) {
    BuiltinRow r;
    r.group = kHdGroupId;
    r.key = key;
    r.hd = field;
    r.shipped = shipped;
    r.midGame = midGame;
    r.advanced = advanced;
    r.section = section;
    r.labelEn = labelEn, r.hintEn = hintEn, r.labelRu = labelRu, r.hintRu = hintRu;
    return r;
}

// The rows in the window's order. Shipped values: the mods' own files, SoD_SP 1.19.3.15's shipped SoD_SP.ini (not a
// player's edited one) and HD's #default#default.ini overridden by #default#sod.ini (docs/hd-options-plan.md 5.1, 5.2;
// checked by the test BuiltinOptions_ShippedValues). midGame: every SoD_SP row (its dialog changes them in a game,
// decision of 2026-12-22); HD's: only what does not change the balance.
constexpr const char* kCombatScreenSection = "combatscreen";
constexpr const char* kFilesSection = "files";

std::vector<BuiltinRow> MakeRows() {
    std::vector<BuiltinRow> r;
    // SoD_SP: growth
    r.push_back(SodSpRow("disablePlague", &S::disablePlague, true, true, "growth", "Plague",
                         "No month of the plague in single player: an ordinary month comes instead.",
                         "Без месяцев Чумы",
                         "В одиночной игре не бывает месяца чумы: вместо него наступает обычный месяц."));
    r.push_back(SodSpRow("disableDoubleGrowth", &S::disableDoubleGrowth, true, true, "growth",
                         "Double Growth",
                         "No month of a creature (double growth and its creatures spawning on the map) in single "
                         "player. With the plague disabled too, every month is ordinary.",
                         "Двойной прирост",
                         "В одиночной игре нет месяцев существа (двойной прирост и появление этих существ на карте). "
                         "Если отключена и чума, каждый месяц обычный."));
    r.push_back(SodSpRow("disableWeeklyGrowth", &S::disableWeeklyGrowth, true, true, "growth",
                         "Weekly Growth",
                         "No random week of a creature with +5 to its growth in single player.",
                         "Еженедельный прирост",
                         "В одиночной игре нет случайной недели существа с +5 к его приросту."));
    // SoD_SP: overflows
    r.push_back(SodSpRow("fixResourcesOverflow", &S::fixResourcesOverflow, true, true, "overflow",
                         "Resource Overflow",
                         "A resource stops at 2147483647 instead of turning negative. Single player only.",
                         "Переполнение ресурсов",
                         "Ресурс останавливается на 2147483647, а не становится отрицательным. Только в одиночной "
                         "игре."));
    r.push_back(SodSpRow("fixPrimaryOverflow", &S::fixPrimaryOverflow, true, true, "overflow",
                         "Primary Overflow",
                         "A primary skill stops at 127 instead of turning negative. Single player only.",
                         "Переполнение навыков",
                         "Первичный навык останавливается на 127, а не становится отрицательным. Только в одиночной "
                         "игре."));
    r.push_back(SodSpRow("fixCreaturesOverflow", &S::fixCreaturesOverflow, true, true, "overflow",
                         "Creature Overflow",
                         "Big stacks keep their whole count when armies are swapped or arranged by the computer, and "
                         "the Whirlpool picks the weakest stack correctly.",
                         "Переполнение существ",
                         "Большие отряды не теряют численность при обмене войсками и расстановке армии компьютером; "
                         "водоворот правильно выбирает слабейший отряд."));
    r.push_back(SodSpRow("qcOverflow", &S::qcOverflow, true, true, "overflow",
                         "Quick Combat Overflow",
                         "The computer's army values and quick battle results do not turn negative for huge armies.",
                         "Переполнения в Быстрой Битве",
                         "Оценка армий и итог быстрых боёв компьютера не становятся отрицательными у огромных армий."));
    // SoD_SP: adventure map
    r.push_back(SodSpRow("movementBugs", &S::movementBugs, true, true, "adventure", "Movement Bugs",
                         "Lighthouses help only their owner's heroes, the Angel Wings fly at expert level, Summon "
                         "Boat brings no boat onto an event, the Seer's luck reward is valued correctly.",
                         "Баги очков перемещения",
                         "Маяки помогают только героям владельца, Крылья ангела дают полёт экспертного уровня, "
                         "Вызов корабля не ставит корабль на событие, награда провидца удачей оценивается верно."));
    r.push_back(SodSpRow("admiralBugFix", &S::admiralBugFix, true, true, "adventure",
                         "Admiral's Hat Bug",
                         "Boarding and landing with the Admiral's Hat keep the hero's share of movement correctly.",
                         "Баг Шляпы Адмирала",
                         "При посадке на корабль и высадке со Шляпой адмирала запас хода сохраняется правильно."));
    r.push_back(SodSpRow("heroFusion", &S::heroFusion, true, true, "adventure",
                         "Hero Fusion",
                         "Two heroes can never end up on the same cell (through a boat, a prison, a gate or a swap).",
                         "Слияние героев",
                         "Два героя не могут оказаться на одной клетке (через корабль, тюрьму, врата или обмен)."));
    r.push_back(SodSpRow("hireable", &S::hireable, true, true, "adventure", "Tavern Heroes",
                         "A hero the map maker did not allow a player to hire does not come to that player's tavern "
                         "after its death or dismissal. The option is for multiplayer: in single player SoD_SP always "
                         "does so.",
                         "Герои в тавернах",
                         "Герой, которого автор карты не разрешил нанимать этому игроку, не появится у него в таверне "
                         "после гибели или увольнения. Опция для сетевой игры и игры за одним компьютером: в "
                         "одиночной игре с SoD_SP так всегда."));
    r.push_back(SodSpRow("eventBug", &S::eventBug, true, true, "adventure", "Repeatable Event",
                         "A one-time event the hero stands on is removed, so it does not fire again when the hero "
                         "leaves. Single player only.",
                         "Повторяющееся событие",
                         "Одноразовое событие под героем удаляется и не срабатывает снова, когда герой уходит. "
                         "Только в одиночной игре."));
    r.push_back(SodSpRow("nagaBank", &S::nagaBank, false, true, "adventure", "Naga Banks",
                         "The Naga Bank rewards sulfur instead of gems. The game's own table already gives sulfur, so it "
                         "matters only where that table (crbanks.txt) was changed. Takes effect in new games.",
                         "Нага Банк",
                         "Банк наг награждает серой вместо самоцветов. В таблице игры уже сера, поэтому разница видна, "
                         "только если таблица (crbanks.txt) изменена. Действует в новых играх."));
    // SoD_SP: combat
    r.push_back(SodSpRow("combatObstacles", &S::combatObstacles, true, true, "combat",
                         "Original Obstacles",
                         "The random numbers of a battle on the screen start from its place on the map when the screen "
                         "opens, whatever was drawn before. Off, and in multiplayer: sounds, idle animations and "
                         "lightning have random numbers of their own and do not touch the battle's.",
                         "Боевые препятствия",
                         "Случайные числа боя на экране отсчитываются от места боя на карте в момент открытия экрана, "
                         "что бы ни выпало до этого. Если выключено и в игре с людьми: у звуков, движений ожидания и "
                         "молний свои случайные числа, боя они не касаются."));
    // SoD_SP.ini: OriginalRNG = 1, CreaturesSplit = 1, CloneBug = 0, BerserkAI = 0. The other state of each is HD+'s
    // (h3/mod/hdplus.h).
    r.push_back(SodSpRow("originalRng", &S::originalRng, true, true, "combat", "Original RNG",
                         "The chances of a battle are drawn as in the original game. Off: HD Mod's way, a battle's "
                         "chances follow from the map and the place of the battle, so the same battle goes the same way "
                         "after a load. In multiplayer creature banks always go HD Mod's way.",
                         "Стандартное RNG",
                         "Случайности боя выпадают как в оригинальной игре. Если выключено, действует способ HD Mod: "
                         "случайности зависят от карты и места боя, поэтому после загрузки тот же бой идёт так же. В "
                         "игре с людьми банки существ всегда идут по способу HD Mod."));
    r.push_back(SodSpRow("creaturesSplit", &S::creaturesSplit, true, true, "combat", "Creature Split",
                         "The number of stacks a wandering monster splits into, and its upgraded stack, follow from the "
                         "place on the map alone, as in the original. Off, and in multiplayer: from the map's name and "
                         "size too (HD Mod).",
                         "Распределение отрядов",
                         "На сколько отрядов делится монстр на карте и есть ли среди них улучшенный, зависит только от "
                         "места, как в оригинале. Если выключено и в игре с людьми: ещё и от названия и размера карты "
                         "(HD Mod)."));
    r.push_back(SodSpRow("cloneBug", &S::cloneBug, false, true, "combat", "Clone Bug",
                         "Clone puts the copy where the original game does, which can be on the cells of a double-wide "
                         "creature itself. Off, and in multiplayer: HD Mod's fix keeps the copy off them.",
                         "Баг Клона",
                         "Клон встаёт туда же, куда в оригинальной игре, в том числе на клетки самого двухклеточного "
                         "существа. Если выключено и в игре с людьми: исправление HD Mod туда его не ставит."));
    r.push_back(SodSpRow("berserkAi", &S::berserkAi, false, true, "combat", "AI Berserk",
                         "A creature under Berserk and the computer's creatures choose the cell to attack from as in the "
                         "original. Off, and in multiplayer: HD Mod's fix, the nearer half of a double-wide target is "
                         "attacked and a flyer never strikes from a cell it cannot land on.",
                         "ИИ Берсерк",
                         "Существо под «Берсерком» и существа компьютера выбирают клетку для атаки как в оригинале. Если "
                         "выключено и в игре с людьми: исправление HD Mod, атакуется ближняя половина двухклеточной "
                         "цели, а летающие не бьют с клетки, где не могут встать."));
    // The adventure screen (block B3 part 1). SoD_SP.ini: AdventureCoordinates = 1, AIMinimap = 1, ResourcesFormat = 1,
    // AdventureCoord = H3Cyan.
    r.push_back(SodSpRow("adventureCoordinates", &S::adventureCoordinates, true, true, "adventure",
                         "Map Coordinates",
                         "In single player the status line shows the map coordinates of the square under the pointer. "
                         "With Alt held it shows how many movement points the way there costs the current hero.",
                         "Координаты карты",
                         "В одиночной игре строка состояния показывает координаты клетки под курсором. При нажатом Alt "
                         "она показывает, сколько единиц перемещения уйдёт у текущего героя на путь туда."));
    r.push_back(SodSpColorRow("colorAdventureCoord", &S::colorAdventureCoord, "H3Cyan", "adventure",
                              "Colour: adventure map coordinates", "The colour of the coordinates in the adventure map's status line.",
                              "Цвет: координаты Карты Приключений", "Цвет координат в строке состояния карты приключений."));
    r.push_back(SodSpRow("aiMinimap", &S::aiMinimap, true, true, "adventure", "AI Minimap",
                         "In single player the minimap stays visible and up to date while the computer players move. The "
                         "original covers it with a shield.",
                         "Миникарта ИИ",
                         "В одиночной игре миникарта видна и обновляется, пока ходят компьютерные игроки. В оригинале "
                         "её закрывает щит."));
    r.push_back(SodSpRow("resourcesFormat", &S::resourcesFormat, true, true, "adventure", "Resources Format",
                         "In single player large amounts of resources are split with commas: 12,345. In the resource "
                         "bar a million and more is shown in thousands (k) or millions (M).",
                         "Формат ресурсов",
                         "В одиночной игре большие числа ресурсов разделены запятыми: 12,345. В строке ресурсов числа "
                         "от миллиона показываются в тысячах (k) или миллионах (M)."));
    r.push_back(SodSpRow("vanish", &S::vanish, true, true, "combat", "Vanishing Bug",
                         "A neutral monster whose upgraded stack alone survived stays on the map with all its "
                         "survivors. Single player only.",
                         "Нейтралы с ул. стеком",
                         "Нейтральный монстр, у которого выжил только улучшенный отряд, остаётся на карте со всеми "
                         "выжившими. Только в одиночной игре."));
    r.push_back(SodSpRow("earthquake", &S::earthquake, true, true, "combat", "Earthquake Bug",
                         "When a tower falls, the defender's first stack is no longer frozen by mistake. Single "
                         "player only.",
                         "Баг Землетрясения",
                         "Когда рушится башня, первый отряд защитника больше не обездвиживается по ошибке. Только в "
                         "одиночной игре."));
    r.push_back(SodSpRow("enchantersFix", &S::enchantersFix, true, true, "combat",
                         "Enchanters Cast Bug",
                         "Enchanters look at each stack of their side, not at the first one again and again.",
                         "Баг авто-бафов Чародеев",
                         "Чародеи проверяют каждый отряд своей стороны, а не первый снова и снова."));
    r.push_back(SodSpRow("anchorBug", &S::anchorBug, true, true, "combat", "Anchor Bug",
                         "40 battlefield obstacle shapes take and draw from their real cell. Single player only.",
                         "Баг препятствий",
                         "40 видов препятствий на поле боя занимают и рисуются от своей настоящей клетки. Только в "
                         "одиночной игре."));
    r.push_back(SodSpRow("fixTurretBug", &S::fixTurretBug, true, true, "combat", "Turret Bug",
                         "Armorer and Air Shield reduce the arrow towers' damage, as in the original game. Off: they "
                         "raise it, as HD Mod's game does. Single player only.",
                         "Фикс стрелк.башен",
                         "Доспехи и Воздушный щит уменьшают урон стрелковых башен, как в оригинальной игре. "
                         "Выключено: увеличивают, как в игре с HD Mod. Только в одиночной игре."));
    // SoD_SP: the combat screen (block B1 part 2)
    r.push_back(SodSpRow("showHitPoints", &S::showHitPoints, true, true, "combatscreen", "Creature HP",
                         "The combat hint line shows the hit points left to the top creature of the stack under the "
                         "pointer.",
                         "Здоровье стека",
                         "Строка подсказки в бою показывает, сколько здоровья осталось у верхнего существа отряда под "
                         "курсором."));
    r.push_back(SodSpRow("showMoveSequence", &S::showMoveSequence, true, true, "combatscreen",
                         "Move Sequence",
                         "The combat hint line shows when the stack under the pointer will act: 0 is the acting stack, 1 the next.",
                         "Очередь хода",
                         "Строка подсказки в бою показывает, каким по счёту ходит отряд под курсором: 0 - тот, кто "
                         "ходит сейчас, 1 - следующий."));
    r.push_back(SodSpRow("combatCoordinates", &S::combatCoordinates, true, true, "combatscreen",
                         "Combat Coordinates",
                         "The combat hint line shows the cell under the pointer, such as (C7), and for a melee attack "
                         "the cell the attacker will stand on.",
                         "Координаты боя",
                         "Строка подсказки в бою показывает клетку под курсором, например (C7), а при ударе вблизи - "
                         "и клетку, на которую встанет атакующий."));
    r.push_back(SodSpRow("quickSpellPanel", &S::quickSpellPanel, true, true, "combatscreen", "Quick Spell Panel",
                         "Ten slots to the left of the battle: the keys 1 to 0 cast their spells at the target kept with "
                         "each. In the spell book a digit puts the spell under the pointer into a slot. Single player, a "
                         "screen of 1076 x 630 or more; a change shows from the next battle.",
                         "Панель заклинаний",
                         "Десять ячеек слева от поля боя: клавиши от 1 до 0 колдуют их заклинания в запомненную цель. "
                         "В книге заклинаний цифра кладёт заклинание под курсором в ячейку. Одиночная игра, экран от "
                         "1076 x 630; изменение видно со следующего боя."));
    r.push_back(SodSpRow("battleQueuePanel", &S::battleQueuePanel, true, true, "combatscreen", "Battle Queue Panel",
                         "The next twelve moves to the right of the battle, with the rounds' numbers. Pointing at a "
                         "picture shows the stack on the field and the other way round. Single player, a screen of "
                         "1076 x 630 or more; a change shows from the next battle.",
                         "Панель очередности хода",
                         "Двенадцать ближайших ходов справа от поля боя с номерами раундов. Курсор на картинке "
                         "показывает отряд на поле, и наоборот. Одиночная игра, экран от 1076 x 630; изменение видно "
                         "со следующего боя."));
    r.push_back(SodSpRow("battleQueueText", &S::battleQueueText, false, true, "combatscreen",
                         "Battle Queue Text",
                         "The order of moves panel shows each stack's cell, such as C7, in place of its count.",
                         "Текст очередности хода",
                         "Панель очереди ходов показывает клетку отряда, например C7, а не число существ."));
    r.push_back(SodSpRow("combatRmbTextbox", &S::combatRmbTextbox, true, true, "combatscreen",
                         "RMB Combat Text",
                         "In single player a right click on an enemy stack opens its window until it is closed, not "
                         "only while the button is held.",
                         "ПКМ диалог",
                         "В одиночной игре правый щелчок по вражескому отряду открывает его окно до закрытия, а не "
                         "только пока нажата кнопка."));
    r.push_back(SodSpRow("realKills", &S::realKills, true, true, "combatscreen", "Real Casualties",
                         "The battle's results in single player do not count lost clones and summoned creatures. The "
                         "experience and necromancy stay the same.",
                         "Реальные потери",
                         "В итогах боя в одиночной игре не показываются погибшие клоны и призванные существа. Опыт и "
                         "некромантия не меняются."));
    r.push_back(SodSpRow("turboAnimation", &S::turboAnimation, true, true, "combatscreen", "Turbo Speed",
                         "Spell effects on a hex of the field and the appearing of summoned creatures get shorter with "
                         "the combat speed; at speeds 9 and 10 they do not wait at all.",
                         "Быстрая Анимация",
                         "Эффекты заклинаний на клетках поля и появление призванных существ укорачиваются вместе со "
                         "скоростью боя; на скоростях 9 и 10 они идут без задержек."));
    r.push_back(SodSpRow("combatAnimation", &S::combatAnimation, true, true, "combatscreen", "Idle creatures keep moving",
                         "Creatures waiting for their turn play their idle animation all the time. In "
                         "SoD_SP it is the H3.CombatAnimation plugin.",
                         "Живые существа в ожидании",
                         "Существа, ждущие своего хода, всё время проигрывают анимацию покоя. В "
                         "SoD_SP это плагин H3.CombatAnimation."));
    r.push_back(SodSpRow("spellDetails", &S::spellDetails, true, true, "interface", "Spell Info",
                         "A right click on a spell in the spell book also tells its numbers: healing, the bonus or "
                         "penalty, the movement cost, the elementals summoned, Land Mine's and Fire Wall's damage.",
                         "Расш.инфо заклинаний",
                         "Правый щелчок по заклинанию в книге показывает и его числа: лечение, прибавку или штраф, "
                         "цену перемещения, число призванных элементалей, урон Минного поля и Огненной стены."));
    r.push_back(SodSpColorRow("colorHitPoints", &S::colorHitPoints, "H3Orange", "combatscreen", "Colour: battle creature hit points",
                              "The colour of the hit points in the combat hint line.", "Цвет: здоровье монстра в бою",
                              "Цвет здоровья в строке подсказки боя."));
    r.push_back(SodSpColorRow("colorKillAll", &S::colorKillAll, "H3Green", "combatscreen", "Colour: maximum count",
                              "The colour of the numbers when the whole stack is killed, healed or raised.",
                              "Цвет: уничтожение всего стека",
                              "Цвет чисел, когда отряд гибнет, лечится или воскресает целиком."));
    r.push_back(SodSpColorRow("colorKillSome", &S::colorKillSome, "H3Red", "combatscreen", "Colour: partial count",
                              "The colour of the numbers when a part of the stack is killed, healed or raised.",
                              "Цвет: уничтожение части стека",
                              "Цвет чисел, когда гибнет, лечится или воскресает часть отряда."));
    r.push_back(SodSpColorRow("colorMoveSequence", &S::colorMoveSequence, "H3Yellow", "combatscreen",
                              "Colour: move sequence", "The colour of the stack's place in the order of moves.",
                              "Цвет: очердность хода", "Цвет номера отряда в очереди ходов."));
    r.push_back(SodSpColorRow("colorBattleCoord", &S::colorBattleCoord, "Black", "combatscreen", "Colour: battle hex coordinates",
                              "The colour of the cell coordinates in the combat hint line.", "Цвет: координаты боевых гексов",
                              "Цвет координат клетки в строке подсказки боя."));
    // SoD_SP: computer players
    r.push_back(SodSpRow("aiCheats", &S::aiCheats, true, true, "ai", "AI Cheats",
                         "Fixes mistakes in the computer's plans: the Necromancy Amplifier, flying and Water Walk, "
                         "Town Portal from cursed ground.",
                         "Отключение читов ИИ",
                         "Исправляет ошибки в планах компьютера: Усилитель некромантии, полёт и хождение по воде, "
                         "Городской портал с проклятой земли."));
    r.push_back(SodSpRow("aiNecromancy", &S::aiNecromancy, true, true, "ai", "AI Necromancy",
                         "In the computer's quick battles skeletons are raised from the loser's army as it was before "
                         "the battle. Single player only.",
                         "Некромантия у ИИ",
                         "В быстрых боях компьютера скелеты поднимаются из армии проигравшего, какой она была до боя. "
                         "Только в одиночной игре."));
    r.push_back(SodSpRow("fastBattleBugs", &S::fastBattleBugs, true, true, "ai",
                         "AI Fast Battle Bugs",
                         "Two fixes in the quick battle's sums: mass spells, a side without melee strength.",
                         "Баги быстрой битвы ИИ",
                         "Две поправки в расчёте быстрого боя: массовые заклинания, сторона без силы в ближнем бою."));
    // HD+ = 1 in the shipped files.
    r.push_back(HdRow("aiSwapper", &H::aiSwapper, true, true, "fixes", "Fix the computer's army swaps",
                      "A computer hero with the Angelic Alliance no longer breaks the game when it weighs up a creature "
                      "without a town, and gives up no stronger stack for a weaker one.",
                      "Исправить обмен войсками у компьютера",
                      "Герой компьютера с Альянсом Ангелов больше не ломает игру, оценивая существо без города, и не "
                      "отдаёт сильный отряд за более слабый."));
    r.push_back(HdRow("mapRules", &H::mapRules, true, true, "fixes", "HD+ rules on the adventure map",
                      "A Dimension Door to a cell that refuses it costs nothing. The nearest town for Town "
                      "Portal counts the level. The fog opens at once for a hired, freed or better scouting "
                      "hero. A visited university shows its skills. One-way monolith entrances are exits too, "
                      "witch huts teach no Navigation, naga banks give gems, saved games of HD+ open. Set-up "
                      "of a map: in new games.",
                      "Правила HD+ на карте приключений",
                      "Дверь измерений в закрытую клетку ничего не стоит. Ближайший город для Портала города "
                      "ищется с учётом уровня карты. Туман открывается сразу для нанятого, освобождённого или "
                      "дальше видящего героя. Посещённый университет показывает свои навыки. Входы "
                      "односторонних монолитов служат и выходами, хижины ведьм не учат навигации, банки наг "
                      "дают самоцветы, открываются сохранения HD+. Подготовка карты - в новых играх."));
    r.push_back(HdRow("aiRules", &H::aiRules, true, true, "fixes", "HD+ fixes of the computer players",
                      "The computer keeps whole numbers of creatures above 32767, values places of luck "
                      "without a wrong cut and plans its way through both ends of one-way monoliths.",
                      "Исправления HD+ для компьютерных игроков",
                      "Компьютер не теряет существ в отрядах больше 32767, верно оценивает места, дающие "
                      "удачу, и прокладывает путь через оба конца односторонних монолитов."));
    r.push_back(SodSpRow("aiMagicMirror", &S::aiMagicMirror, true, true, "ai",
                         "AI Magic Mirror",
                         "A computer hero's spell at a stack under Magic Mirror can be reflected, as a human's is. "
                         "Single player only.",
                         "ИИ и Волшебное Зеркало",
                         "Заклинание героя компьютера в отряд под Магическим зеркалом может отразиться, как и у "
                         "человека. Только в одиночной игре."));
    // SoD_SP: [other] Development
    r.push_back(SodSpRow("development", &S::development, false, true, "devel", "SoD_SP's experimental fixes",
                         "SoD_SP's switch \"Development\": after a battle the rule \"the winner keeps one creature\" "
                         "skips clones and summoned stacks. Its changes to a new map's set-up act in new games.",
                         "Экспериментальные исправления SoD_SP",
                         "Переключатель «Development» в SoD_SP: после боя правило «победитель сохраняет одно "
                         "существо» не учитывает клонов и призванных существ. Изменения в подготовке карты "
                         "действуют в новых играх.",
                         true));
    // HD Mod: its Fix settings
    r.push_back(HdRow("fixRandHeroRandCreatures", &H::fixRandHeroRandCreatures, true, false, "fixes",
                      "Random creatures of placed heroes from their town",
                      "A hero placed on the map with an army of random creatures gets the creatures of the hero's "
                      "town.",
                      "Случайные существа героев на карте из их города",
                      "Герой, поставленный на карту с армией из случайных существ, получает существ своего города."));
    r.push_back(HdRow("fixTavernRumours", &H::fixTavernRumours, true, true, "fixes", "Fix tavern rumours",
                      "The tavern shows the rumour the game marked as told, not another one.",
                      "Исправить слухи в таверне",
                      "Таверна показывает тот слух, который игра отметила рассказанным, а не другой."));
    r.push_back(HdRow("fixRmgStartingHeroInPrison", &H::fixRmgStartingHeroInPrison, true, true, "fixes",
                      "No starting heroes in random maps' prisons",
                      "The prisons of a generated map never hold a hero chosen as a starting hero in the lobby.",
                      "Без стартовых героев в тюрьмах случайных карт",
                      "В тюрьмах созданной карты нет героев, выбранных стартовыми в лобби."));
    r.push_back(HdRow("fixRmgAnyUnknownErrors", &H::fixRmgAnyUnknownErrors, true, true, "fixes",
                      "Report the random map generator's failures",
                      "A failure of the random map generator shows a message, and you stay in the lobby.",
                      "Сообщать о сбоях генератора карт",
                      "Сбой генератора случайных карт показывает сообщение, и вы остаётесь в лобби."));
    r.push_back(HdRow("fixReplayAi7Days", &H::fixReplayAi7Days, true, true, "fixes",
                      "Fix the replay of the computer's moves",
                      "The replay of the computer's moves skips records of no player (left after a player out of "
                      "towns for 7 days loses).",
                      "Исправить показ ходов компьютера",
                      "Показ ходов компьютера пропускает записи без игрока (остаются после проигрыша игрока, 7 дней "
                      "жившего без городов)."));
    r.push_back(HdRow("fixLobbyMapTime", &H::fixLobbyMapTime, true, true, "fixes", "Dates of the maps' files",
                      "The scenario selection shows the date of a map's file, not only of a saved game's.",
                      "Дата файла карты",
                      "Окно выбора сценария показывает дату файла и у карт, а не только у сохранений."));
    // HD's launcher: UI.Ext.ScenarioMgr.Folders = 1; the file names have no switch of their own there.
    r.push_back(HdRow("mapFolders", &H::mapFolders, true, true, "interface", "Folders of maps and saves",
                      "The lists of maps and saved games show the folders inside Maps and games. A click or Enter opens "
                      "a folder, \"..\" goes back; games are saved into the open folder. Works with Setup of a new "
                      "game on.",
                      "Папки карт и сохранений",
                      "Списки карт и сохранений показывают папки внутри Maps и games. Щелчок или Enter открывает папку, "
                      "«..» возвращает назад; игра сохраняется в открытую папку. Работает вместе с настройкой "
                      "новой игры."));
    r.push_back(HdRow("mapFileNames", &H::mapFileNames, true, true, "interface", "File names in the lists",
                      "The right button on a map or a saved game in the list shows its whole name; for a map, its file's "
                      "name too.",
                      "Имена файлов в списках",
                      "Правая кнопка мыши на карте или сохранении в списке показывает полное название, а для карты - и "
                      "имя её файла."));
    r.push_back(HdRow("scenarioSetup", &H::scenarioSetup, true, true, "interface", "Setup of a new game",
                      "A random map asks for a template, the teams and the kinds of roads, and its settings are kept for "
                      "the next time. A click on a town or a hero in the starting options opens a table to choose from, "
                      "the right button shows more about the hero.",
                      "Настройка новой игры",
                      "Для случайной карты можно выбрать шаблон, команды и виды дорог, а её настройки запоминаются. "
                      "Щелчок по городу или герою в начальных условиях открывает таблицу для выбора, правая кнопка "
                      "показывает о герое больше."));
    r.push_back(HdRow("renameRandomMaps", &H::renameRandomMaps, true, true, "interface", "Names of random maps",
                      "The file and the title of a random map hold the players, the date and the template; the original "
                      "writes over its fifteen files.",
                      "Имена случайных карт",
                      "В имени файла и в названии случайной карты стоят игроки, дата и шаблон; оригинал пишет поверх "
                      "своих пятнадцати файлов."));
    r.push_back(HdRow("randomMapRules", &H::randomMapRules, true, true, "interface", "HD+ rules of the random maps",
                      "Neutral zones of a random map get their creatures as in HD+: only towns of their terrain, and "
                      "one zone in ten without a town. The map's number depends on the date.",
                      "Правила HD+ для случайных карт",
                      "Существа нейтральных зон случайной карты - как в HD+: только городов своей местности, а каждая "
                      "десятая зона без города. Номер карты зависит от даты."));
    r.push_back(HdRow("computerHeroes", &H::computerHeroes, true, true, "interface", "Computer players of a random map",
                      "The towns of the computer players of a random map may be chosen too, and the choice is kept. Their "
                      "heroes may be chosen as well, but as in HD+ the game begins without them.",
                      "Компьютерные игроки случайной карты",
                      "Компьютерным игрокам случайной карты тоже можно выбрать города, и выбор сохраняется. Можно выбрать "
                      "и героев, но, как и в HD+, игра начинается без них."));
    r.push_back(HdRow("hotSeatNames", &H::hotSeatNames, true, true, "interface", "Second player of a hot seat",
                      "The second player of a hot seat game has a name from the start, and Enter accepts the names.",
                      "Второй игрок за одним компьютером",
                      "У второго игрока за одним компьютером сразу есть имя, а Enter принимает имена."));
    r.push_back(HdRow("dayStampSaves", &H::dayStampSaves, true, true, "interface", "A save for every day",
                      "Each new day is saved into a file of its own, named after the map, the month, the week and the "
                      "day; the window for saving opens in the map's folder with them. Games of a hot seat are marked "
                      "[hotseat] and are also saved as GAME_BEGIN when they start.",
                      "Сохранение каждого дня",
                      "Каждый новый день сохраняется в свой файл с именем карты, месяцем, неделей и днём; в папке карты "
                      "с этими файлами открывается и окно сохранения. Игры за одним компьютером помечены [hotseat] и "
                      "сохраняются в самом начале под именем GAME_BEGIN."));
    r.push_back(HdRow("fixMapsOver5000", &H::fixMapsOver5000, true, true, "fixes", "More than 5000 maps or saves",
                      "The scenario selection lists any number of files; the original fails when there are more than "
                      "5000.",
                      "Больше 5000 карт или сохранений",
                      "Окно выбора сценария показывает любое число файлов; в оригинале больше 5000 приводит к сбою."));
    r.push_back(HdRow("fixLobbyArrows", &H::fixLobbyArrows, true, true, "fixes", "Arrows of the starting options",
                      "The right arrows beside a player's town, hero and bonus no longer look pressed all the time.",
                      "Стрелки начальных условий",
                      "Правые стрелки у города, героя и бонуса игрока больше не выглядят всё время нажатыми."));
    // HD Mod: HD.SoD's always-on hooks
    r.push_back(HdRow("sodTownPortalConfirm", &H::sodTownPortalConfirm, true, true, "hdsod",
                      "Ask before a Town Portal",
                      "Town Portal to the nearest town first asks for confirmation with the town's name.",
                      "Спрашивать перед Городским порталом",
                      "Городской портал в ближайший город сначала спрашивает подтверждение с названием города."));
    r.push_back(HdRow("sodReplay", &H::sodReplay, true, true, "hdsod", "HD's replay of the computer's moves",
                      "HD's own replay: records of no player are skipped, the view is kept, only Esc stops it.",
                      "Показ ходов компьютера в версии HD",
                      "Показ ходов в версии HD: записи без игрока пропускаются, видимость сохраняется, прервать "
                      "можно только клавишей Esc.",
                      true));
    r.push_back(HdRow("sodHeroBoatDummy", &H::sodHeroBoatDummy, true, true, "hdsod", "No crash: a hero's boat is missing",
                      "A hero in a boat the game cannot find gets an empty boat instead of a crash.",
                      "Без вылета, если пропал корабль героя",
                      "Герой в корабле, которого игра не находит, получает пустой корабль вместо сбоя.", true));
    r.push_back(HdRow("sodNewMapClearRecords", &H::sodNewMapClearRecords, true, true, "hdsod",
                      "Clear the map start's replay records",
                      "The replay records the map's start made (the shroud, the heroes) are dropped before play, as "
                      "HD does.",
                      "Очищать записи показа при начале карты",
                      "Записи для показа ходов, сделанные при начале карты (туман, герои), удаляются перед игрой, "
                      "как в HD.",
                      true));
    r.push_back(HdRow("sodShipyardsOffMap", &H::sodShipyardsOffMap, true, true, "hdsod",
                      "Loading: a hero outside the map",
                      "A save with a hero standing outside the map loads without damage: the hero is not put back there.",
                      "Загрузка, если герой стоит вне карты",
                      "Сохранение, в котором герой стоит за краем карты, загружается без порчи данных: герой туда не возвращается.", true));
    r.push_back(HdRow("mapRepair", &H::mapRepair, true, true, "hdsod", "Repair of the map",
                      "Heroes, towns and map cells that contradict each other are put right before the adventure "
                      "screen is drawn and after a replay, as HD does. A healthy game does not change.",
                      "Исправление карты",
                      "Герои, города и клетки карты, противоречащие друг другу, исправляются перед показом карты и "
                      "после повтора ходов, как в HD. Исправная игра не меняется.",
                      true));
    r.push_back(HdRow("sodCellGuards", &H::sodCellGuards, true, true, "hdsod", "No damage by objects outside the map",
                      "Hiding or showing an object whose place is outside the map is skipped and cannot damage the "
                      "game's data.",
                      "Без порчи игры объектами вне карты",
                      "Скрытие и показ объекта, стоящего вне карты, пропускаются и не портят данные игры.",
                      true));
    // HD Mod: its files (block HD-D1; h3/res/overlay.h). HD installs these at its start; here a switch in the running
    // game reaches the resources loaded after it (the archives' row: the next start).
    r.push_back(HdRow("commonFiles", &H::commonFiles, true, true, kFilesSection, "HD's own pictures",
                      "The game uses HD Mod's pictures (its folder _HD3_Data\\Common) in place of its own. "
                      "Switched off, only HD's own windows keep theirs. Pictures already loaded change after a restart.",
                      "Собственные картинки HD",
                      "Игра берёт картинки HD Mod (папка _HD3_Data\\Common) вместо своих. Без опции они остаются "
                      "только у окон самого HD. Уже загруженные картинки сменятся после перезапуска."));
    r.push_back(HdRow("defFallback", &H::defFallback, true, true, kFilesSection, "Replace missing sprites",
                      "A missing picture is replaced by HD Mod's spare one without a message, and wrongly ordered frames "
                      "of three pictures (a spell, a creature, a flag) are put right.",
                      "Замена отсутствующих спрайтов",
                      "Вместо отсутствующей картинки без сообщения берётся запасная из HD Mod, а перепутанные кадры трёх "
                      "картинок (заклинание, существо, флаг) встают на место.",
                      true));
    r.push_back(HdRow("lodNotFoundOff", &H::lodNotFoundOff, true, true, kFilesSection, "Start without an extra archive",
                      "The game starts when one of its additional archives (.lod files) is missing. Takes effect at the next "
                      "start.",
                      "Запуск без дополнительного архива",
                      "Игра запускается, даже если нет одного из дополнительных архивов с картинками и текстами (файлов "
                      ".lod). Действует со следующего запуска.",
                      true));
    r.push_back(HdRow("textFilesBugs", &H::textFilesBugs, true, true, kFilesSection, "Fix older text files",
                      "Repairs text files of older or translated editions as they load: lines whose inserted names and "
                      "numbers do not fit the game, a decimal comma in the heroes' table, an extra column in the "
                      "creatures' table. Takes effect at the next start.",
                      "Исправлять старые файлы текстов",
                      "Чинит при загрузке файлы текстов старых и переведённых изданий: строки, где вставляемые имена и "
                      "числа не подходят игре, запятую в дробях таблицы героев, лишний столбец таблицы существ. "
                      "Действует со следующего запуска.",
                      true));
    r.push_back(HdRow("firstRunDefaults", &H::firstRunDefaults, true, true, "fixes", "HD's starting preferences",
                      "The game starts with HD's preferences: the fastest combat speed, the battle's grid, shaded hexes "
                      "and army information shown, no spells cast in automatic combat. Takes effect at the next start.",
                      "Начальные настройки HD",
                      "Игра начинает с настройками HD: самая быстрая скорость боя, видны сетка, подсветка клеток и "
                      "сведения об отрядах, автобой не колдует. Действует со следующего запуска.",
                      true));
    // HD Mod: its sound settings (block HD-D2). MusicPatch and NewSoundLibs have no row: the reference already plays
    // HD's format and ours has no Miles version check, so both would change nothing (re/notes/hd_mod.md "Block D2").
    r.push_back(HdRow("asyncSounds", &H::asyncSounds, true, true, "sound", "Do not wait for sounds",
                      "The game does not wait for sounds to end: quicksand, land mine and wall-hit sounds play "
                      "without a pause, and the battle music follows HD's rule.",
                      "Не ждать окончания звуков",
                      "Игра не ждёт окончания звуков: звуки зыбучих песков, минного поля и попадания в стену "
                      "играют без паузы, боевая музыка включается по правилу HD."));
    // HD Mod: the adventure map (block B0). HD's #default#default.ini: UI.MapGrid = 1.
    r.push_back(HdRow("mapGrid", &H::mapGrid, true, true, "adventure", "Map grid button",
                      "HD's adventure map menu (F5 or the middle mouse button) gets a button that shows or hides a grid "
                      "over the map's squares. Needs the moves in the adventure panel.",
                      "Кнопка сетки карты",
                      "В меню карты приключений HD (F5 или средняя кнопка мыши) появляется кнопка, которая показывает "
                      "или прячет сетку клеток карты. Нужны действия на панели карты приключений."));
    // HD Mod: the adventure screen (block B3 part 1). HD's #default#default.ini: UI.Ext.AdvMgr = 1,1,1 (bits 1 and 4
    // here), UI.ReplayOwnTurn = 1, UI.Ext.TownPortalDlg = 1; #default#sod.ini overrides none of them.
    r.push_back(HdRow("extAdvMgr", &H::extAdvMgr, true, true, "adventure", "Moves in the adventure panel",
                      "Troops can be moved, merged and split right in the panel under the map's lists, with the same keys "
                      "as in the town. Alt with a click puts a hero or a town first in the list, Shift and Ctrl move a "
                      "town up and down. F5 or the middle mouse button opens HD's menu, G the thieves' guild, B the "
                      "marketplace; D asks before a hero spends a whole day digging.",
                      "Действия на панели карты приключений",
                      "Отряды можно переставлять, объединять и делить прямо на панели под списками, теми же клавишами, "
                      "что и в городе. Щелчок с Alt ставит героя или город первым в списке, с Shift и Ctrl - двигает "
                      "город вверх и вниз. F5 или средняя кнопка мыши открывает меню HD, G - гильдию воров, B - рынок; "
                      "D спрашивает, прежде чем герой потратит весь день на раскопки."));
    r.push_back(HdRow("replayOwnTurn", &H::replayOwnTurn, true, true, "adventure", "Replay of your own turn",
                      "HD's adventure map menu gets a button that shows your moves of this turn again. Needs the moves in "
                      "the adventure panel.",
                      "Повтор своего хода",
                      "В меню карты приключений HD появляется кнопка, которая ещё раз показывает ваши действия в этот "
                      "ход. Нужны действия на панели карты приключений."));
    r.push_back(HdRow("advMovementHints", &H::advMovementHints, true, true, "adventure", "Movement points and artifacts",
                      "The status line shows the movement points of a hero in the list, a right click on the green bar "
                      "beside the portrait shows them in a window. An artifact on the map is called by its name, and a "
                      "right click shows its picture.",
                      "Единицы перемещения и артефакты",
                      "Строка состояния показывает единицы перемещения героя из списка, а правый щелчок по зелёной "
                      "полоске у портрета - в окне. Артефакт на карте называется по имени, правый щелчок показывает его "
                      "картинку."));
    r.push_back(HdRow("townPortalDlg", &H::townPortalDlg, true, true, "adventure", "Larger Town Portal window",
                      "Town Portal and the Castle Gate show the towns with their pictures; the minimap shows the chosen "
                      "town before you confirm.",
                      "Большое окно «Городского портала»",
                      "«Городской портал» и Врата замка показывают города с картинками, а миникарта - место выбранного "
                      "города ещё до подтверждения."));
    // HD.SoD's own window, always there with HD (no setting): a row of ours so that it can be turned off.
    r.push_back(HdRow("questLog", &H::questLog, true, true, "adventure", "Quest log with pictures",
                      "The quest log shows what each quest asks for in pictures and the days left; a click on a quest "
                      "shows its place on the map. Needs HD's own pictures.",
                      "Журнал заданий с картинками",
                      "Журнал заданий показывает картинками, что нужно для каждого задания, и сколько дней осталось; "
                      "щелчок по заданию показывает его место на карте. Нужны картинки HD."));
    // HD's launcher: UI.Suits = 1.
    r.push_back(HdRow("suits", &H::suits, true, true, "interface", "Costumes",
                      "Ctrl + 1..9 in the hero screen remembers what the hero wears; 1..9 there or on the map puts it "
                      "on, with Shift the other artifacts stay on; 0 undoes the last change.",
                      "Наборы артефактов",
                      "Ctrl + 1..9 в окне героя запоминает надетые артефакты; 1..9 там же или на карте надевает их, с "
                      "Shift остальные артефакты остаются надетыми; 0 отменяет последнюю смену."));
    // HD's launcher: "Save before each battle". #default#sod.ini: Misc.BattleSaver = 1.
    r.push_back(HdRow("battleSaver", &H::battleSaver, true, true, "adventure", "Save before each battle",
                      "The game is saved under the name BATTLE as it was before the step that led into the battle. The "
                      "next battle writes over it.",
                      "Сохранение перед каждой битвой",
                      "Перед каждой битвой игра сохраняется под именем BATTLE - такой, какой была до шага, который "
                      "привёл к битве. Следующая битва записывает его заново."));
    // HD Mod: object messages in the status bar (block B0 parts 2-3). Shipped on as HD ships it (#default#sod.ini:
    // UI.AdvMgr.SkipMapMsgs=1): the status bar shows HD's line (TBottomViewResourceMessage's hook 0x010b20a0).
    r.push_back(HdRow("skipMapMessages", &H::skipMapMessages, true, true, "adventure", "Object messages in the status bar",
                      "Visiting an object shows its OK message as a line in the status bar instead of a dialog; "
                      "free dwellings, the refugee camp and the war machine factory skip their question.",
                      "Сообщения объектов в строке состояния",
                      "Посещение объекта показывает его сообщение строкой в строке состояния вместо окна; "
                      "бесплатные жилища, лагерь беженцев и фабрика машин не задают вопрос."));
    // HD Mod: the combat screen (block B1 part 1). HD's defaults: UI.Ext.CombatMgr "1 , 1" (bit 2 on); AskQB 0:
    // HD clears it while HD+ is on, and HD ships with <HD+> = 1.
    r.push_back(HdRow("extCombatMgr", &H::extCombatMgr, true, true, "combat", "Quick finish of a battle (Q)",
                      "In a battle against the computer, Q offers to finish the battle as a quick combat. After 30 "
                      "rounds of it the battle returns to the screen and the round count starts again from 1.",
                      "Быстрое завершение битвы (Q)",
                      "В битве против компьютера клавиша Q предлагает завершить битву как быстрый бой. Если за 30 "
                      "раундов битва не кончилась, она возвращается на экран, а счёт раундов начинается заново с 1."));
    // HD Mod: the combat bar (block C4). Shipped on: UI.Ext.CombatMgr "1 , 1", Fix.Cosmetic 1.
    r.push_back(HdRow("bigCombatBar", &H::bigCombatBar, true, true, kCombatScreenSection, "Taller battle bar",
                      "On a screen 644 pixels high or more the battle bar gets a line of its own for hints, and the battle "
                      "log keeps its two lines. A click on the log or the H key opens the whole log; the mouse wheel "
                      "scrolls it. L asks and leaves the battle to load a game.",
                      "Высокая панель боя",
                      "На экране высотой от 644 точек у панели боя есть отдельная строка подсказок, а журнал боя остаётся в своих "
                      "двух строках. Щелчок по журналу или клавиша H открывает его целиком, колесо мыши прокручивает. "
                      "Клавиша L после вопроса выходит из боя к загрузке игры."));
    r.push_back(HdRow("cosmeticCombatBar", &H::cosmeticCombatBar, true, true, kCombatScreenSection, "HD's battle bar picture",
                      "On a screen larger than 800x600: HD Mod's tidier picture of the battle bar, its buttons moved a "
                      "pixel or two to fit it.",
                      "Картинка панели боя из HD",
                      "На экране больше 800x600: более аккуратная картинка панели боя из HD Mod; кнопки сдвинуты на пиксель-другой под неё."));
    r.push_back(HdRow("alwaysHeroInfo", &H::alwaysHeroInfo, true, true, kCombatScreenSection, "Keep the heroes' panels",
                      "On a screen wider than 955, while the creature information of the combat options is on, the "
                      "panels of both heroes stay beside the battlefield. The I key turns this on and off in a battle.",
                      "Панели героев всегда видны",
                      "На экране шире 955 точек, пока в настройках боя включены сведения о существах, панели обоих героев "
                      "остаются рядом с полем боя. Клавиша I в бою включает и выключает это."));
    r.push_back(HdRow("askQuickBattle", &H::askQuickBattle, false, true, "combat", "Ask about quick combat",
                      "In a network game with quick combat on, a battle against the computer first asks whether to "
                      "fight it as a quick combat. HD Mod does not ask in a single-player game: there a battle can be replayed "
                      "from its results window. Needs \"Quick finish of a battle (Q)\".",
                      "Спрашивать о быстром бое",
                      "В сетевой игре с включённым быстрым боем битва против компьютера сначала спрашивает, проводить "
                      "ли её быстро. В одиночной игре HD Mod не спрашивает: там битву можно переиграть из окна итогов. Нужна опция «Быстрое завершение битвы (Q)»."));
    r.push_back(HdRow("replayBattle", &H::replayBattle, true, true, "combat", "Replay a battle",
                      "The results window of a battle against the computer has a Cancel button: the result is thrown "
                      "away, the armies and heroes are put back and you fight the same battle again yourself.",
                      "Переиграть битву",
                      "В окне итогов битвы против компьютера есть кнопка отмены: результат не засчитывается, армии и "
                      "герои возвращаются, и вы проводите эту же битву заново сами."));
    r.push_back(HdRow("quickCombat", &H::quickCombat, true, true, "combat", "Quick combat first",
                      "Every battle of yours is first fought quickly by the computer, as HD Mod does out of the box; with "
                      "\"Replay a battle\" the results window lets you fight it again yourself. The Quick Combat box of the "
                      "system options is this switch.",
                      "Сначала быстрый бой",
                      "Каждую вашу битву сначала быстро проводит компьютер, как в HD Mod по умолчанию; с опцией "
                      "«Переиграть битву» в окне итогов можно провести её заново самому. Галочка «Быстрый бой» в настройках игры - это та же "
                      "опция."));
    r.push_back(HdRow("cursorShadowAlwaysOn", &H::cursorShadowAlwaysOn, true, true, "combat",
                      "Keep the hex shadow after a quick combat",
                      "The original turns the combat option \"Show mouse hex shadow\" off after every quick combat; "
                      "with this it stays as set.",
                      "Не выключать тень клетки после быстрого боя",
                      "Оригинал выключает настройку боя «тень под курсором» после каждого быстрого боя; с этой "
                      "опцией она остаётся как выбрана."));
    // HD Mod: the interface (block B2). HD installs UI.Ext.SpellBook by default (#default#sod.ini has no key). Its
    // pictures (SpelBk2, HD_TStat) are in _HD3_Data\Common (commonFiles above); without them the original's book
    // opens (ours; HD keeps its layout over the game's placeholder picture).
    r.push_back(HdRow("spellBook", &H::spellBook, true, true, "interface", "Extended spell book",
                      "The spell book shows 24 spells per spread (12 per page) on a full-screen page. Its picture "
                      "comes from HD's files (SpelBk2, HD_TStat); without them the usual book opens.",
                      "Расширенная книга заклинаний",
                      "Книга заклинаний показывает 24 заклинания на развороте (по 12 на странице) на весь экран. "
                      "Картинка берётся из файлов HD (SpelBk2, HD_TStat); без них открывается обычная книга."));
    // HD.UI.Ext.SpellScroll (#default#default.ini: 1).
    r.push_back(HdRow("spellScroll", &H::spellScroll, true, true, "interface", "Spell pictures on scrolls",
                      "A spell scroll shows the picture of its spell: on the hero screen, in the hero meeting, at the "
                      "artifact merchant, in the kingdom overview, on the altar, in messages and under the pointer.",
                      "Картинки заклинаний на свитках",
                      "Свиток заклинания показывает картинку своего заклинания: на экране героя, при встрече героев, у "
                      "торговца артефактами, в обзоре королевства, на алтаре, в сообщениях и под курсором."));
    r.push_back(HdRow("cosmetic", &H::cosmetic, true, true, "interface", "Tidier windows",
                      "The right-click windows of heroes, towns, garrisons and creatures, the hill fort and the "
                      "university use the player's colours and HD's frame. HD's corrected pictures of buildings, "
                      "buttons and the phoenix are used. Those already loaded change after a restart.",
                      "Аккуратные окна",
                      "Окна по правому щелчку (герой, город, гарнизон, существа), форт на холме и университет "
                      "окрашены в цвета игрока и обведены рамкой HD. Берутся исправленные HD картинки зданий, "
                      "кнопок и феникса. Уже загруженные сменятся после перезапуска."));
    r.push_back(HdRow("sliderWheel", &H::sliderWheel, true, true, "interface", "Mouse wheel in lists",
                      "The mouse wheel scrolls the list the pointer is level with.", "Колесо мыши в списках",
                      "Колесо мыши прокручивает список, напротив которого стоит указатель."));
    r.push_back(HdRow("restartCheck", &H::restartCheck, true, true, "fixes", "Check the map before a restart",
                      "Restarting a scenario whose map file is gone shows a message instead of losing the game.",
                      "Проверять карту перед перезапуском",
                      "Если файл карты пропал, вместо перезапуска сценария показывается сообщение, и игра не "
                      "теряется."));
    // HD Mod: the system's widgets and the fonts (block B6). HD's defaults (Settings, #default#default.ini):
    // Fix.Font.HighlightedText=1, Fix.Font.NegativeShift=1, UI.Ext.TextEditBox=1,1, UI.MsgBox.DblClickSelect=1,
    // UI.MainMenu.ShowSysMenu=1, UI.ClipCursor=1 (#default#sod.ini repeats only the last). H3.TextColor has no
    // setting: it is in force with the SoD_SP pack that carries it.
    r.push_back(HdRow("textEditBox", &H::textEditBox, true, true, "interface", "Better text input",
                      "Text boxes take the letters of the current keyboard layout, Ctrl+C and Ctrl+V copy and paste, "
                      "Ctrl with the arrows moves by words, Ctrl+Backspace deletes a word, and a click places the "
                      "cursor.",
                      "Удобный ввод текста",
                      "Поля ввода принимают буквы текущей раскладки, Ctrl+C и Ctrl+V копируют и вставляют, Ctrl со "
                      "стрелками двигает курсор по словам, Ctrl+Backspace удаляет слово, щелчок ставит курсор."));
    r.push_back(HdRow("msgBoxDblClick", &H::msgBoxDblClick, true, true, "interface", "Double click chooses a reward",
                      "In a message box with a choice, a double click takes the chosen item at once, as Enter does.",
                      "Выбор награды двойным щелчком",
                      "В окне с выбором двойной щелчок сразу подтверждает выбранное, как клавиша Enter."));
    r.push_back(HdRow("mainMenuSysMenu", &H::mainMenuSysMenu, true, true, "interface", "System options in the main menu",
                      "F5 or the middle mouse button opens the system options in the main menu, the game type menu and "
                      "the campaign choice.",
                      "Системные настройки в главном меню",
                      "F5 или средняя кнопка мыши открывает системные настройки в главном меню, в выборе типа игры и в "
                      "выборе кампании."));
    r.push_back(HdRow("clipCursor", &H::clipCursor, true, true, "interface", "Ctrl keeps the cursor in the window",
                      "While Ctrl is held, the mouse cursor cannot leave the game's window.",
                      "Ctrl удерживает курсор в окне",
                      "Пока нажат Ctrl, курсор мыши не может выйти за пределы окна игры."));
    r.push_back(HdRow("clipCursorToggle", &H::clipCursorToggle, false, true, "interface",
                      "Ctrl+Tab locks the cursor in the window",
                      "Ctrl+Tab keeps the mouse cursor in the game's window until it is pressed again (instead of "
                      "holding Ctrl).",
                      "Ctrl+Tab запирает курсор в окне",
                      "Ctrl+Tab удерживает курсор мыши в окне игры до повторного нажатия (вместо удержания Ctrl)."));
    r.push_back(HdRow("smoothWalk", &H::smoothWalk, false, true, "adventure", "Smooth walk of heroes",
                      "The map glides under a walking hero with every picture of the display instead of 20 steps a "
                      "second. HD Mod does this in one of its output modes only (OpenGL).",
                      "Плавная ходьба героев",
                      "Карта плавно едет под идущим героем с частотой экрана, а не рывками 20 раз в секунду. В HD Mod "
                      "это есть только в одном из режимов вывода (OpenGL)."));
    r.push_back(HdRow("textColors", &H::textColors, true, true, "interface", "Coloured text",
                      "Texts of maps and mods can be coloured: the author gives a colour by its name or its number. Braces "
                      "can be typed in text boxes.",
                      "Цветной текст",
                      "Тексты карт и модов могут быть цветными: автор задаёт цвет названием или числом. Фигурные скобки "
                      "можно вводить в полях ввода."));
    r.push_back(HdRow("fixFontHighlight", &H::fixFontHighlight, true, true, "fixes", "Highlighted text on every line",
                      "A highlighted {text} stays highlighted after it wraps to the next line. In the original the "
                      "highlight ends with the line.",
                      "Выделение текста на всех строках",
                      "Выделенный {текст} остаётся выделенным после переноса на следующую строку. В оригинале "
                      "выделение кончается вместе со строкой."));
    r.push_back(HdRow("fixFontNegativeShift", &H::fixFontNegativeShift, true, true, "fixes",
                      "Even edge of text lines",
                      "Non-English letters that reach over their neighbour are placed correctly at a line's edge. With "
                      "the Russian texts the game always does so.",
                      "Ровный край строк",
                      "Буквы не английского алфавита, которые заходят на соседнюю, правильно встают у края строки. С "
                      "русскими текстами игра всегда делает так.", true));
    // HD Mod: the town screen (block B5 part 1). HD's defaults: HD.UI.Ext.TownMgr "1 , 1" (#default#default.ini; bit 1
    // on), UI.QuickArmyManagementMode 0, UI.RecruitDlg.AutoSet 1, UI.RecruitDlg.AutoSet.Max 0 (#default#sod.ini).
    r.push_back(HdRow("extTownMgr", &H::extTownMgr, true, true, "town", "Quick army management in towns",
                      "In the town screen and the garrison windows, Shift / Ctrl / Alt clicks on a troop split, "
                      "gather, dismiss or move stacks; Ctrl on a portrait or F10 swaps the two armies; G opens the "
                      "thieves' guild, B the marketplace, Space moves or swaps the heroes. On screens larger than 800x600 "
                      "a click on a creature under the town's name recruits it (Ctrl: all of them at once, Alt: all "
                      "without the upgrade), a click on the fort's picture recruits from every dwelling. Tab opens the chat line.",
                      "Быстрое управление армией в городе",
                      "На экране города и в окнах гарнизона щелчки с Shift / Ctrl / Alt по отряду делят, собирают, "
                      "увольняют или переносят отряды; Ctrl по портрету или F10 меняет армии местами; G открывает "
                      "гильдию воров, B рынок, пробел переводит или меняет героев. На экранах больше 800x600 щелчок по "
                      "существу под названием города нанимает его (Ctrl: сразу всех, Alt: всех без улучшения), "
                      "щелчок по картинке форта нанимает из всех жилищ. Tab открывает строку чата."));
    r.push_back(HdRow("quickArmy", &H::quickArmyMode, false, true, "interface", "Quick army management: halves",
                      "Shift splits a stack in half into the first empty slot (instead of evenly over the creature's "
                      "stacks), and Ctrl+Alt moves a stack to the same slot of the other army first.",
                      "Быстрое управление армией: пополам",
                      "Shift делит отряд пополам в первую пустую ячейку (а не поровну между отрядами существа), а "
                      "Ctrl+Alt переносит отряд сначала в ту же ячейку другой армии."));
    r.push_back(HdRow("recruitAutoSet", &H::recruitAutoSet, true, true, "town", "Recruit window starts at one",
                      "The recruit window opens with one creature to buy; Max toggles between all and one, and "
                      "choosing another creature keeps the amount.",
                      "Окно найма начинает с одного",
                      "Окно найма открывается с одним существом к покупке; «Макс» переключает между всеми и одним, "
                      "выбор другого существа сохраняет количество."));
    r.push_back(HdRow("recruitAutoSetMax", &H::recruitAutoSetMax, false, true, "town", "Recruit window starts at all",
                      "With \"Recruit window starts at one\" the recruit window opens with all the creatures the player "
                      "can buy.",
                      "Окно найма начинает со всех",
                      "Вместе с опцией «Окно найма начинает с одного» окно найма открывается со всеми существами, которых можно купить."));
    // Block B5 part 1b: #default#sod.ini's AvailableInsteadGrowth 1, HD.Fix.Crit.MpNotMeTownQV 1. (The pack
    // ExchangeHeroesCastle is an option of our mod: our_mod.cpp.)
    r.push_back(HdRow("showAvailable", &H::showAvailable, true, true, "town", "Available creatures in the town panel",
                      "With quick army management in towns on, the town screen's creature panel shows how many "
                      "creatures can be recruited; the weekly growth is told in the status line.",
                      "Доступные существа на панели города",
                      "Вместе с быстрым управлением армией в городе панель существ показывает, сколько существ можно "
                      "нанять; недельный прирост виден в строке состояния."));
    r.push_back(HdRow("fixTownQuickView", &H::fixTownQuickView, true, true, "town", "Town list quick view fix",
                      "A right click on an empty cell of the town list during another player's turn shows nothing; "
                      "the original game crashes.",
                      "Исправление просмотра в списке городов",
                      "Правый щелчок по пустой ячейке списка городов в чужой ход ничего не показывает; оригинальная "
                      "игра вылетает."));
    // Block C6: HD's extensions of the game's windows (#default#default.ini: all on).
    r.push_back(HdRow("heroScreen", &H::heroScreen, true, true, "windows", "Extended hero screen",
                      "The hero screen has a button for the whole backpack. A click with Shift / Ctrl / Alt splits, "
                      "gathers or dismisses troops, and on an artifact takes it off or puts it on; a middle click on a "
                      "worn slot shows what fits it; a right click assembles or takes apart combination artifacts; the "
                      "wheel turns the backpack.",
                      "Расширенный экран героя",
                      "На экране героя есть кнопка всего рюкзака. Щелчок с Shift / Ctrl / Alt делит, собирает или "
                      "увольняет отряды, а по артефакту снимает или надевает его; средняя кнопка на ячейке показывает, "
                      "что в неё подходит; правый щелчок собирает и разбирает сборные артефакты; колесо листает рюкзак."));
    r.push_back(HdRow("levelUpWindow", &H::levelUpWindow, true, true, "windows", "Extended level-up window",
                      "A click on the portrait in the level-up window opens the hero's screen; a double click on a "
                      "skill takes it at once.",
                      "Расширенное окно нового уровня",
                      "Щелчок по портрету в окне нового уровня открывает экран героя, двойной щелчок по навыку сразу "
                      "выбирает его."));
    r.push_back(HdRow("heroMeeting", &H::heroMeeting, true, true, "windows", "Extended heroes' meeting",
                      "The meeting of two heroes shows their primary skills and has buttons that give or swap whole "
                      "armies and all the artifacts, and open the backpacks. Clicks with Shift / Ctrl / Alt move troops "
                      "and artifacts at once.",
                      "Расширенная встреча героев",
                      "Окно встречи двух героев показывает их первичные навыки; кнопки передают или обменивают армии и "
                      "все артефакты, открывают рюкзаки. Щелчки с Shift / Ctrl / Alt сразу переносят отряды и "
                      "артефакты."));
    r.push_back(HdRow("artMerchant", &H::artMerchant, true, true, "town", "Sell the fifth artifact",
                      "The artifact merchants also show the hero's fifth miscellaneous slot, and after a sale the next "
                      "artifact of the backpack stays chosen.",
                      "Продажа пятого артефакта",
                      "Торговцы артефактами показывают и пятую разную ячейку героя, а после продажи следующий артефакт "
                      "рюкзака остаётся выбранным."));
    r.push_back(HdRow("fixMerchantBackpack", &H::fixMerchantBackpack, true, true, "town",
                      "No empty places in the backpack at merchants",
                      "A backpack with empty places between its artifacts is put in order before the artifact merchants "
                      "open.",
                      "Рюкзак без пустых мест у торговцев",
                      "Рюкзак с пустыми местами между артефактами приводится в порядок перед открытием торговцев "
                      "артефактами."));
    r.push_back(HdRow("kingdomDwellings", &H::kingdomDwellings, true, true, "windows", "Dwellings in the kingdom overview",
                      "The Elemental Conflux and the Golem Factory are shown as themselves in the kingdom overview; the "
                      "original counts them as other dwellings.",
                      "Жилища в обзоре королевства",
                      "Обзор королевства показывает Конфлюкс элементалей и Фабрику големов как они есть; оригинал "
                      "считает их другими жилищами."));
    r.push_back(HdRow("extCombatOptions", &H::extCombatOptions, true, true, "windows", "Leave a battle from its options",
                      "The battle's options window has buttons to load a game, restart the scenario and go to the main "
                      "menu.",
                      "Выход из боя через его настройки",
                      "В окне настроек боя есть кнопки загрузки игры, перезапуска сценария и главного меню."));
    // #default#default.ini has InviteHero 1, #default#sod.ini puts `<UI.Tavern.InviteHero> = 0` over it; ours is on
    // (decision, 2026-12-27).
    r.push_back(HdRow("inviteHero", &H::inviteHero, true, true, "town", "Invite a hero in the tavern",
                      "The tavern has a portrait with two arrows: the hero chosen there takes the place of the one you hire. "
                      "It is free, for the player only, and not in multiplayer.",
                      "Приглашение героя в таверне",
                      "В таверне есть портрет с двумя стрелками: выбранный там герой займёт место нанятого. Это бесплатно, "
                      "действует только для игрока и не работает в игре с людьми."));
    for (BuiltinRow& own : OurModRows()) r.push_back(std::move(own));
    return r;
}

// The sections used in more than one place.
constexpr const char* kTownSection = "town";
constexpr const char* kAdventureSection = "adventure";
constexpr const char* kWindowsSection = "windows";
constexpr const char* kInterfaceSection = "interface";

const std::vector<GroupTexts>& Groups() {
    static const std::vector<GroupTexts> groups = {
        {kSodSpGroupId,
         "SoD_SP",
         "SoD_SP's fixes and options (version 1.19.3). Switched on, its fixes without an option are in force too. "
         "Off: the original game.",
         "SoD_SP",
         "Исправления и опции SoD_SP (версия 1.19.3). Когда включено, действуют и его исправления без отдельной "
         "опции. Выключено - оригинальная игра.",
         "SoD_SP as shipped",
         "SoD_SP как в поставке",
         {{kAdventureSection, {"Adventure map", "Карта приключений"}},
          {"combat", {"Combat", "Бой"}},
          {kCombatScreenSection, {"Battle screen", "Экран боя"}},
          {kInterfaceSection, {"Interface", "Интерфейс"}},
          {"growth", {"Creature growth", "Прирост существ"}},
          {"ai", {"Computer players", "Компьютерные игроки"}},
          {"overflow", {"Overflows", "Переполнения"}},
          {"devel", {"Experimental", "Экспериментальное"}}}},
        {kHdGroupId,
         "HD Mod",
         "HD Mod's game fixes (HD.SoD). Off: the original game.",
         "HD Mod",
         "Исправления игры из HD Mod (HD.SoD). Выключено - оригинальная игра.",
         "HD Mod as shipped",
         "HD Mod как в поставке",
         {{kAdventureSection, {"Adventure map", "Карта приключений"}},
          {"combat", {"Combat", "Бой"}},
          {kCombatScreenSection, {"Battle screen", "Экран боя"}},
          {kTownSection, {"Town", "Город"}},
          {kWindowsSection, {"Game windows", "Окна игры"}},
          {kInterfaceSection, {"Interface", "Интерфейс"}},
          {"sound", {"Sound", "Звук"}},
          {"fixes", {"HD fixes", "Исправления HD"}},
          {"hdsod", {"HD.SoD", "HD.SoD"}},
          {kFilesSection, {"Files", "Файлы"}}}},
        OurModTexts(),
    };
    return groups;
}

json::Value Str(const std::string& s) { return json::Value::MakeString(s, 0); }

ModPackage MakePackage(const GroupTexts& g, std::vector<std::string>* problems) {
    // The manifest is validated as a mod's (ValidateManifest) under a stand-in id: the groups' ids are reserved.
    const std::string standIn = std::string("builtin_") + g.id;
    json::Value m = json::Value::MakeObject(0);
    m.Add("schema", json::Value::MakeInt(kManifestSchema, 0));
    m.Add("id", Str(standIn));
    m.Add("version", Str("1.0.0"));
    m.Add("defaultLanguage", Str("en"));
    json::Value settings = json::Value::MakeObject(0);
    settings.Add("version", json::Value::MakeInt(1, 0));
    json::Value options = json::Value::MakeArray(0);
    json::Value presetValues = json::Value::MakeObject(0);
    std::map<std::string, std::string> en, ru;
    en["mod.name"] = g.nameEn, en["mod.description"] = g.descEn;
    ru["mod.name"] = g.nameRu, ru["mod.description"] = g.descRu;
    en["lock.map"] = "Set by the map";
    ru["lock.map"] = "Задано картой";
    en["switch.label"] = std::string(g.nameEn) + " on";
    ru["switch.label"] = std::string(g.nameRu) + " включён";
    en["switch.hint"] = std::string("Off: none of its changes are in force. On: ") + g.nameEn + "'s fixes below are in force.";
    ru["switch.hint"] = std::string("Выключено: его изменения не действуют. Включено: действуют исправления ") + g.nameRu +
                        " ниже.";
    en["switch.off"] = std::string(g.nameEn) + " is off: none of its changes are in force. Switch it on above.";
    ru["switch.off"] = std::string(g.nameRu) + " выключен: его изменения не действуют. Включите его выше.";
    if (std::string(g.id) == kOursGroupId) {  // whatever the name is
        en["switch.hint"] = "Off: none of the features below. On: those chosen below are in force.";
        ru["switch.label"] = std::string("Мод «") + g.nameRu + "» включён";
        ru["switch.hint"] = "Выключено: возможностей ниже нет. Включено: действуют те, что отмечены ниже.";
        ru["switch.off"] = std::string("Мод «") + g.nameRu + "» выключен: его возможностей в игре нет. Включите его выше.";
    }
    en["switch.waitsOn"] = std::string(g.nameEn) + " is switched on and takes effect from the next game.";
    ru["switch.waitsOn"] = std::string(g.nameRu) + " включён и подействует со следующей игры.";
    std::map<std::string, std::vector<std::string>> bySection;
    for (const BuiltinRow& r : BuiltinRows()) {
        if (std::string(r.group) != g.id) continue;
        json::Value o = json::Value::MakeObject(0);
        o.Add("key", Str(r.key));
        o.Add("type", Str(r.color ? "color" : "bool"));
        o.Add("scope", Str("rule"));
        o.Add("lockable", json::Value::MakeBool(true, 0));
        if (r.midGame) o.Add("midGame", json::Value::MakeBool(true, 0));
        if (r.inDevelopment) o.Add("inDevelopment", json::Value::MakeBool(true, 0));
        if (r.advanced) o.Add("visibility", Str("advanced"));
        const std::string k = std::string("option.") + r.key;
        o.Add("default", r.color ? Str(r.shippedColor) : json::Value::MakeBool(false, 0));
        presetValues.Add(r.key, r.color ? Str(r.shippedColor) : json::Value::MakeBool(r.shipped, 0));
        options.Push(std::move(o));
        en[k + ".label"] = r.labelEn, en[k + ".hint"] = r.hintEn;
        ru[k + ".label"] = r.labelRu, ru[k + ".hint"] = r.hintRu;
        bySection[r.section].push_back(r.key);
    }
    settings.Add("options", std::move(options));
    json::Value layout = json::Value::MakeArray(0);
    for (const auto& [id, names] : g.sections) {
        json::Value grp = json::Value::MakeObject(0);
        grp.Add("group", Str(id));
        json::Value items = json::Value::MakeArray(0);
        for (const std::string& key : bySection[id]) items.Push(Str(key));
        grp.Add("items", std::move(items));
        layout.Push(std::move(grp));
        en["group." + std::string(id)] = names.first;
        ru["group." + std::string(id)] = names.second;
    }
    settings.Add("layout", std::move(layout));
    const bool ours = std::string(g.id) == kOursGroupId;
    const std::string preset = ours ? kOursShippedPreset : std::string(g.id) == kSodSpGroupId ? kSodSpShippedPreset : kHdShippedPreset;
    json::Value presets = json::Value::MakeArray(0);
    json::Value p = json::Value::MakeObject(0);
    p.Add("id", Str(preset));
    p.Add("values", std::move(presetValues));
    presets.Push(std::move(p));
    settings.Add("presets", std::move(presets));
    settings.Add("defaultPreset", Str(preset));
    en["preset." + preset] = g.presetEn;
    ru["preset." + preset] = g.presetRu;

    ModPackage pkg;
    pkg.folder = std::string("<built-in ") + g.id + ">";
    pkg.texts["en"] = std::move(en);
    pkg.texts["ru"] = std::move(ru);
    pkg.decl.builtin = true;
    ValidateManifest(m, &settings, "settings", pkg.texts, {}, pkg.decl, pkg.diagnostics);
    for (const Diagnostic& d : pkg.diagnostics)
        if (problems) problems->push_back(std::string(g.id) + ": " + d.Text());
    pkg.broken = pkg.ErrorCount() > 0;
    pkg.decl.id = g.id;
    pkg.decl.builtin = true;
    pkg.decl.defaultEnabled = ours;
    pkg.decl.selfContained = ours;
    for (const BuiltinRow& r : BuiltinRows())
        if (std::string(r.group) == g.id && r.everyones) pkg.decl.selfContained = false;
    // Both mods write a changed option to their ini for good, a game running or not.
    pkg.decl.keepMidGame = true;
    // HD's own switches in play, the boxes of the system options (0x0109a050, 0x010b3200): open in a network game too.
    if (std::string(g.id) == kHdGroupId)
        for (OptionDecl& o : pkg.decl.options) o.keepMidGame = o.key == "quickCombat" || o.key == "skipMapMessages";
    return pkg;
}

bool Is(const ModStore& store, int m, const char* group) {
    return m >= 0 && m < store.Count() && store.Mod(m).pkg.decl.builtin && store.Mod(m).pkg.decl.id == group;
}

void SetField(const BuiltinRow& r, int value, Options& out) {
    if (r.sodsp) out.sodsp.*(r.sodsp) = value != 0;
    if (r.hd) out.hd.*(r.hd) = value != 0;
    if (r.ours) out.ours.*(r.ours) = value != 0;
}

}  // namespace

const std::vector<BuiltinRow>& BuiltinRows() {
    static const std::vector<BuiltinRow> rows = MakeRows();
    return rows;
}

int BuiltinSodSpIndex(const BuiltinRow& row) {
    if (!row.sodsp) return -1;
    for (int i = 0; i < SodSpSession::kOptionCount; ++i)
        if (SodSpOptionField(i) == row.sodsp) return i;
    return -1;
}

std::vector<ModPackage> BuiltinPackages() {
    std::vector<ModPackage> out;
    for (const GroupTexts& g : Groups()) out.push_back(MakePackage(g, nullptr));
    return out;
}

std::vector<std::string> BuiltinPackagesProblems() {
    std::vector<std::string> problems;
    for (const GroupTexts& g : Groups()) MakePackage(g, &problems);
    return problems;
}

const BuiltinRow* BuiltinRowOf(const ModStore& store, int m, int o) {
    if (m < 0 || m >= store.Count() || !store.Mod(m).pkg.decl.builtin) return nullptr;
    const ModDecl& d = store.Mod(m).pkg.decl;
    if (o < 0 || o >= int(d.options.size())) return nullptr;
    for (const BuiltinRow& r : BuiltinRows())
        if (d.id == r.group && d.options[size_t(o)].key == r.key) return &r;
    return nullptr;
}

void ApplyBuiltinOption(const ModStore& store, int m, int o, Options& out) {
    const BuiltinRow* r = BuiltinRowOf(store, m, o);
    if (!r) return;
    if (r->color) {
        out.sodsp.*(r->color) = store.Effective(m, o).text;
        return;
    }
    SetField(*r, store.Active(m) ? int(store.Effective(m, o).i) : 0, out);
}

void ChangeBuiltinOption(const ModStore& store, int m, int o) {
    ApplyBuiltinOption(store, m, o, Current());
    const BuiltinRow* r = BuiltinRowOf(store, m, o);
    if (r && r->sodsp == &S::heroFusion) SodSpSessionState().fusionTraits = Current().sodsp.heroFusion ? 1 : 0;
}

void ApplyBuiltinOptions(const ModStore& store, Options& out) {
    for (int m = 0; m < store.Count(); ++m) ApplyBuiltinGroup(store, m, out);
}

void ApplyBuiltinGroup(const ModStore& store, int m, Options& out) {
    if (!store.Mod(m).pkg.decl.builtin || store.Mod(m).pkg.broken) return;
    if (Is(store, m, kSodSpGroupId)) out.sodsp.loaded = out.sodsp.hdPlus = store.Active(m);
    if (Is(store, m, kHdGroupId)) out.hd.loaded = out.hd.plus = store.Active(m);  // HD.TE's fixed hooks; HD+
    for (int o = 0; o < int(store.Mod(m).pkg.decl.options.size()); ++o) ApplyBuiltinOption(store, m, o, out);
}

const std::vector<std::pair<std::string, std::string>>& MovedOptions() {
    static const std::vector<std::pair<std::string, std::string>> moved = {
        {"hd.exchangeHeroes", "ours.exchangeHeroes"},  // 2026-12-26: HD Mod's group had it
    };
    return moved;
}

std::string OptionIdNow(const std::string& id) {
    for (const auto& [before, now] : MovedOptions())
        if (id == before) return now;
    return id;
}

std::string BuiltinLockedBy(const ModStore& store, int m, int o) {
    const BuiltinRow* r = BuiltinRowOf(store, m, o);
    if (!r || !store.Context().inGame) return "";
    const int index = BuiltinSodSpIndex(*r);
    if (index < 0 || SodSpSessionState().locks[size_t(index)] == SodSpSession::kNotLocked) return "";
    return store.Text(m, "lock.map");
}

}  // namespace h3::mod
