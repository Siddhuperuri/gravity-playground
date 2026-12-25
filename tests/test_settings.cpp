#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <stdexcept>

#include "astronomy/SceneCatalog.hpp"
#include "core/AppSettings.hpp"
#include "core/Fuzzy.hpp"

using namespace gravity;
namespace fs = std::filesystem;

namespace {

struct Settings : testing::Test {
    fs::path folder = fs::temp_directory_path() / ("gravity_settings_" + std::string(testing::UnitTest::GetInstance()->current_test_info()->name()));
    void SetUp() override {
        fs::remove_all(folder);
        fs::create_directories(folder);
    }
    void TearDown() override { fs::remove_all(folder); }
};

TEST_F(Settings, RoundTrip) {
    AppSettings s;
    s.theme = Theme::LightLab;
    s.quality = Quality::Ultra;
    s.adaptiveResolution = true;
    s.uiScale = 1.25f;
    s.AddRecent(fs::u8path("C:/scenes/caf\u00e9.gplay.json"));
    s.AddRecent("b.gplay.json");
    s.AddRecent("b.gplay.json");
    s.ToggleFavourite("Earth");
    s.ToggleFavourite("Moon");
    s.ToggleFavourite("Earth");
    for (int i = 0; i < 12; ++i) s.AddUsed(std::to_string(i));
    s.AddUsed("5");
    EXPECT_FALSE(s.keys.Assign(Action::Trails, {'J', false, false}));
    std::string error;
    ASSERT_TRUE(SaveSettings(folder / "config.json", s, error)) << error;
    const AppSettings t = LoadSettings(folder / "config.json");
    EXPECT_EQ(SettingsText(t), SettingsText(s));
    EXPECT_EQ(t.recent.size(), 2u);
    EXPECT_TRUE(t.IsFavourite("Moon"));
    EXPECT_FALSE(t.IsFavourite("Earth"));
    ASSERT_EQ(t.used.size(), 10u);
    EXPECT_EQ(t.used[0], "5");
    EXPECT_EQ(t.used[1], "11");
    EXPECT_EQ(t.keys.Text(Action::Trails), "J");
}

TEST_F(Settings, ADamagedFileGivesStandardSettings) {
    std::ofstream(folder / "config.json") << R"({"theme": 7, "quality": "Best", "uiScale": -3, "recent": "x", "keys": {"save": "Ctrl+Nonsense"}})";
    AppSettings expected;
    expected.uiScale = 0.75f;
    EXPECT_EQ(SettingsText(LoadSettings(folder / "config.json")), SettingsText(expected));
    std::ofstream(folder / "config.json") << "{oops";
    EXPECT_EQ(SettingsText(LoadSettings(folder / "config.json")), SettingsText(AppSettings()));
}

TEST_F(Settings, KeysAreUniqueAndReadable) {
    KeyMap keys;
    for (std::size_t i = 0; i < kActionCount; ++i) {
        const Action a = static_cast<Action>(i);
        EXPECT_FALSE(keys.Assign(a, keys[a])) << InfoOf(a).name;  // no standard key is used twice
        EXPECT_EQ(ParseChord(keys.Text(a)), keys[a]);
    }
    EXPECT_EQ(keys.Assign(Action::Grid, keys[Action::Save]), Action::Save);
    EXPECT_EQ(keys.Text(Action::Grid), "");
}

TEST_F(Settings, ACrashIsNoticedAndAProperEndIsNot) {
    { SessionGuard first(folder); EXPECT_TRUE(first.owns()); EXPECT_FALSE(first.previousCrashed()); SessionGuard second(folder); EXPECT_FALSE(second.owns()); }
    EXPECT_FALSE(SessionGuard(folder).previousCrashed());
    try {
        SessionGuard guard(folder);
        std::ofstream(guard.autosaveFile()) << "work";
        throw std::runtime_error("crash");
    } catch (const std::exception&) {
    }
    for (int i = 0; i < 2; ++i) {  // closing without an answer must not lose the backup
        SessionGuard next(folder);
        EXPECT_TRUE(next.previousCrashed());
        EXPECT_TRUE(fs::exists(next.autosaveFile()));
        next.KeepForNextStart();
    }
    { SessionGuard answered(folder); }
    EXPECT_FALSE(fs::exists(folder / "autosave.gplay.json"));
}

TEST(AdaptiveResolution, SettlesWithoutSwinging) {
    float scale = 1.0f;
    for (int i = 0; i < 200; ++i) scale = AdaptRenderScale(scale, 30.0 * scale * scale, 60);  // too slow at full size
    const float settled = scale;
    EXPECT_LT(30.0 * scale * scale, 1000.0 / 60.0);
    for (int i = 0; i < 50; ++i) scale = AdaptRenderScale(scale, 30.0 * scale * scale, 60);
    EXPECT_FLOAT_EQ(scale, settled);
    EXPECT_FLOAT_EQ(AdaptRenderScale(0.5f, 500.0, 60), 0.5f);
    EXPECT_FLOAT_EQ(AdaptRenderScale(1.0f, 1.0, 60), 1.0f);
}

TEST(ProjectTemplates, AllExist) {
    for (const SceneCatalog::Template& t : SceneCatalog::kTemplates) EXPECT_NE(SceneCatalog::Find(t.scene), nullptr) << t.name;
}

TEST(Fuzzy, PrefersWordStarts) {
    EXPECT_GT(FuzzyScore("sv", "Save"), 0);
    EXPECT_EQ(FuzzyScore("xyz", "Save"), 0);
    EXPECT_GT(FuzzyScore("bs", "Bake simulation"), FuzzyScore("bs", "Subsystem absolute"));
    EXPECT_GT(FuzzyScore("save", "Save"), FuzzyScore("save", "Save as..."));
}

}

TEST_F(Settings, RemembersTheAgreementAndMotion) {
    const std::filesystem::path file = folder / "agreement.json";
    AppSettings s;
    EXPECT_EQ(s.acceptedLegal, 0);  // nobody has agreed for the user
    s.acceptedLegal = 1;
    s.animations = s.intro = false;
    std::string error;
    ASSERT_TRUE(SaveSettings(file, s, error)) << error;
    const AppSettings back = LoadSettings(file);
    EXPECT_EQ(back.acceptedLegal, 1);
    EXPECT_FALSE(back.animations || back.intro);
}
