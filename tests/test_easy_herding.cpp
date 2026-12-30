#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

#include "core/i18n.hpp"
#include "core/json_flat.hpp"
#include "core/theme.hpp"
#include "herding/herd_eval.hpp"

#define REQUIRE(cond)                                                                              \
    do {                                                                                           \
        if (!(cond)) {                                                                             \
            std::cerr << "[FAIL] " << __FILE__ << ":" << __LINE__ << " (" << #cond << ")\n";      \
            std::exit(1);                                                                          \
        }                                                                                          \
    } while (0)

namespace {

std::string readWholeFile(const std::wstring& path) {
    std::ifstream ifs(path, std::ios::binary);
    REQUIRE(ifs.is_open());
    std::ostringstream oss;
    oss << ifs.rdbuf();
    return oss.str();
}

void testCattleEnumClassification() {
    REQUIRE(HerdEval::isCattleEnumKey("RIDEABLE_ANIMAL_Cow"));
    REQUIRE(HerdEval::isCattleEnumKey("RIDEABLE_ANIMAL_Cow01"));
    REQUIRE(HerdEval::isCattleEnumKey("RIDEABLE_ANIMAL_Cow03"));
    REQUIRE(HerdEval::isCattleEnumKey("RIDEABLE_ANIMAL_Bull01"));
    REQUIRE(HerdEval::isCattleEnumKey("AMBIENT_Steer"));
    REQUIRE(!HerdEval::isCattleEnumKey("RIDEABLE_ANIMAL_Horse01"));
    REQUIRE(!HerdEval::isCattleEnumKey("ANIMAL_Wolf01"));
    REQUIRE(!HerdEval::isCattleEnumKey("PLAYER"));
    REQUIRE(!HerdEval::isCattleEnumKey(""));
    std::cout << "[PASS] Cattle enum key classification\n";
}

void testSquadRoleClassification() {
    REQUIRE(HerdEval::classifySquadName("cows01_squad") == HerdSquadRole::MainHerd);
    REQUIRE(HerdEval::classifySquadName("herd_main") == HerdSquadRole::MainHerd);
    REQUIRE(HerdEval::classifySquadName("straggle_squad") == HerdSquadRole::Straggler);
    REQUIRE(HerdEval::classifySquadName("stray_cows") == HerdSquadRole::Straggler);
    REQUIRE(HerdEval::classifySquadName("return_squad") == HerdSquadRole::Returning);
    REQUIRE(HerdEval::classifySquadName("goal_squad") == HerdSquadRole::Goal);
    REQUIRE(HerdEval::classifySquadName("corral_pen") == HerdSquadRole::Goal);
    REQUIRE(HerdEval::classifySquadName("soutlaw01") == HerdSquadRole::Other);
    REQUIRE(HerdEval::classifySquadName("rentalallies") == HerdSquadRole::Other);
    std::cout << "[PASS] Squad role classification\n";
}

void testLeaderSelection() {
    Vec3 player{ 0.0f, 100.0f, 0.0f };

    std::vector<HerdCowSample> cows = {
        { 101, true,  false, true,  HerdEval::kBlipHerd,     { 50.0f, 100.0f, 50.0f } },
        { 102, true,  false, false, HerdEval::kBlipHerd,     { 10.0f, 100.0f, 10.0f } },
        { 103, true,  false, false, HerdEval::kBlipHerdMain, { 15.0f, 100.0f, 12.0f } },
        { 104, true,  false, false, HerdEval::kBlipHerd,     { 12.0f, 100.0f, 14.0f } },
    };
    REQUIRE(HerdEval::selectHerdLeader(cows, 102, player) == 103);

    cows[2].blipIcon = HerdEval::kBlipHerd;
    REQUIRE(HerdEval::selectHerdLeader(cows, 102, player) == 102);

    REQUIRE(HerdEval::selectHerdLeader(cows, 101, player) == 102);

    std::vector<HerdCowSample> straysOnly = {
        { 201, false, true, false, -1, { 30.0f, 100.0f, 0.0f } },
        { 202, false, true, false, -1, {  8.0f, 100.0f, 0.0f } },
    };
    REQUIRE(HerdEval::selectHerdLeader(straysOnly, 0, player) == 202);
    std::cout << "[PASS] Herd leader selection priority\n";
}

void testObjectiveTargetAndPace() {
    Vec3 leader{ 100.0f, 80.0f, 100.0f };
    Vec3 target{};
    bool isWp = false;

    std::vector<RawBlipInfo> blips = {
        { HerdEval::kBlipHerd,           { 105.0f, 80.0f, 105.0f } },
        { HerdEval::kBlipMapDestination, { 150.0f, 80.0f, 100.0f } },
        { HerdEval::kBlipObjective,      { 220.0f, 80.0f, 100.0f } },
        { HerdEval::kBlipObjective,      { 101.0f, 80.0f, 100.0f } },
    };
    REQUIRE(HerdEval::selectObjectiveTarget(blips, leader, target, isWp));
    REQUIRE(!isWp);
    REQUIRE(std::fabs(target.x - 220.0f) < 0.01f);

    std::vector<RawBlipInfo> wpOnly = {
        { HerdEval::kBlipHerd,           { 105.0f, 80.0f, 105.0f } },
        { HerdEval::kBlipMapDestination, { 180.0f, 80.0f, 140.0f } },
    };
    REQUIRE(HerdEval::selectObjectiveTarget(wpOnly, leader, target, isWp));
    REQUIRE(isWp);
    REQUIRE(std::fabs(target.x - 180.0f) < 0.01f);

    REQUIRE(HerdEval::selectLeaderObjectiveMoveType(10.0f, 100.0f) == 2);
    REQUIRE(HerdEval::selectLeaderObjectiveMoveType(25.0f, 100.0f) == 1);
    REQUIRE(HerdEval::selectLeaderObjectiveMoveType(42.0f, 100.0f) == 0);
    REQUIRE(HerdEval::selectLeaderObjectiveMoveType(10.0f,   2.0f) == 0);
    std::cout << "[PASS] Objective blip target selection and pace matching\n";
}

void testCowAssistDecisions() {
    REQUIRE(HerdEval::decideCowAction(true,  false, false, 50.0f, 10.0f, 22.0f, true, true) == CowAssistAction::None);
    REQUIRE(HerdEval::decideCowAction(false, true,  false, 50.0f, 10.0f, 22.0f, true, true) == CowAssistAction::None);
    REQUIRE(HerdEval::decideCowAction(false, false, false,  8.5f, 10.0f, 22.0f, true, true) == CowAssistAction::None);
    REQUIRE(HerdEval::decideCowAction(false, false, false, 11.0f, 10.0f, 22.0f, true, true) == CowAssistAction::GuideTrot);
    REQUIRE(HerdEval::decideCowAction(false, false, false, 16.5f, 10.0f, 22.0f, true, true) == CowAssistAction::GuideRun);
    REQUIRE(HerdEval::decideCowAction(false, false, false, 23.0f, 10.0f, 22.0f, true, true) == CowAssistAction::RegroupTeleport);

    REQUIRE(HerdEval::decideCowAction(false, false, true,  8.0f, 10.0f, 22.0f, false, true) == CowAssistAction::GuideRun);
    REQUIRE(HerdEval::decideCowAction(false, false, true, 17.0f, 10.0f, 22.0f, false, true) == CowAssistAction::RegroupTeleport);
    REQUIRE(HerdEval::decideCowAction(false, false, true, 17.0f, 10.0f, 22.0f, false, false) == CowAssistAction::None);
    std::cout << "[PASS] Cow steering and anti-stampede decisions\n";
}

void testRegroupFormationSlots() {
    Vec3 leader{ 100.0f, 80.0f, 200.0f };
    Vec3 s0 = HerdEval::computeRegroupSlot(leader, 0.0f, -1.0f, 0);
    Vec3 s1 = HerdEval::computeRegroupSlot(leader, 0.0f, -1.0f, 1);
    Vec3 s2 = HerdEval::computeRegroupSlot(leader, 0.0f, -1.0f, 2);
    Vec3 s3 = HerdEval::computeRegroupSlot(leader, 0.0f, -1.0f, 3);

    REQUIRE(s0.z > leader.z + 3.0f);
    REQUIRE(HerdEval::horizontalDistance(s0, s1) >= 2.0f);
    REQUIRE(HerdEval::horizontalDistance(s1, s2) >= 4.0f);
    REQUIRE(s3.z > s0.z + 2.0f);
    REQUIRE(HerdEval::horizontalDistance(leader, s3) < 9.0f);
    std::cout << "[PASS] Staggered regroup formation geometry\n";
}

void testLocalizationParity() {
    std::wstring root = PROJECT_SOURCE_DIR_W;
    std::wstring enPath = root + L"/lang/en_US.json";
    std::wstring ptPath = root + L"/lang/pt_BR.json";

    I18n en;
    I18n pt;
    REQUIRE(en.loadFromFile(enPath));
    REQUIRE(pt.loadFromFile(ptPath));

    std::unordered_map<std::string, std::string> enMap;
    std::unordered_map<std::string, std::string> ptMap;
    std::string err;
    REQUIRE(JsonFlat::parseObject(readWholeFile(enPath), enMap, err));
    REQUIRE(JsonFlat::parseObject(readWholeFile(ptPath), ptMap, err));
    REQUIRE(enMap.size() > 20);
    REQUIRE(enMap.size() == ptMap.size());
    for (const auto& [k, _] : enMap) {
        REQUIRE(ptMap.count(k) == 1);
        REQUIRE(!ptMap[k].empty());
    }
    std::cout << "[PASS] Locale JSON parity (" << enMap.size() << " keys)\n";
}

void testThemes() {
    std::wstring root = PROJECT_SOURCE_DIR_W;
    Theme neutral;
    Theme western;
    REQUIRE(neutral.loadFromFile(root + L"/themes/neutral.json"));
    REQUIRE(western.loadFromFile(root + L"/themes/western.json"));

    ThemeColor c{};
    REQUIRE(Theme::parseColor("#FF22C55E", c) && c.a == 255 && c.r == 0x22 && c.g == 0xC5 && c.b == 0x5E);
    REQUIRE(!Theme::parseColor("not-a-color", c));
    std::cout << "[PASS] Theme loading and color parsing\n";
}

}

int main() {
    testCattleEnumClassification();
    testSquadRoleClassification();
    testLeaderSelection();
    testObjectiveTargetAndPace();
    testCowAssistDecisions();
    testRegroupFormationSlots();
    testLocalizationParity();
    testThemes();
    std::cout << "All 8 Easy Herding unit test suites PASSED!\n";
    return 0;
}
