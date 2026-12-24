#include <gtest/gtest.h>

#include <cstring>
#include <ctime>
#include <string>

extern "C" {
#include "marco_info.h"
#include "marco_layout.h"
#include "marco_teams.h"
#include "marco_text.h"
}

namespace
{

time_t ChileTime(int year, int month, int day, int hour, int minute)
{
    setenv("TZ", "CLT4CLST,M9.1.6/24,M4.1.6/24", 1);
    tzset();
    struct tm local = {};
    local.tm_year = year - 1900;
    local.tm_mon = month - 1;
    local.tm_mday = day;
    local.tm_hour = hour;
    local.tm_min = minute;
    local.tm_isdst = -1;
    return mktime(&local);
}

int NextNameMaxPx()
{
    return MARCO_TEXT_MAX_X - (MARCO_TEXT_X + MARCO_LOGO_INFO_X + MARCO_VS_GAP_X);
}

int PrevLineMaxPx()
{
    return MARCO_TEXT_MAX_X - MARCO_TEXT_X;
}

}  // namespace

TEST(MarcoFootball, FreshNextMatchKeepsRivalDateAndPrevious)
{
    const char *json =
        "{\"updated\":\"2026-12-20T08:00:00\",\"team\":\"Universidad de Chile\","
        "\"next\":{\"opponent\":\"Everton\",\"competition\":\"Liga de Primera\","
        "\"kickoff\":\"2026-12-27T18:00:00\"},"
        "\"previous\":{\"opponent\":\"Colo-Colo\",\"competition\":\"Copa Chile\","
        "\"score\":\"1-1\"}}";
    marco_football_t view;
    marco_football_from_json(json, ChileTime(2026, 12, 24, 15, 0), &view);
    EXPECT_EQ(view.status, MARCO_FOOTBALL_HAS_NEXT);
    EXPECT_STREQ(view.opponent, "Everton");
    ASSERT_GE(view.count, 5);
    EXPECT_STREQ(view.lines[0], "Everton");
    EXPECT_STREQ(view.lines[1], "27/12/2026");
    EXPECT_STREQ(view.lines[2], "18:00hrs");
    EXPECT_STREQ(view.lines[3], "Liga de Primera");
    EXPECT_STREQ(view.lines[4], "Previo: U 1 - 1 Colo-Colo");
    EXPECT_STREQ(view.lines[5], "Copa Chile");
}

TEST(MarcoFootball, StaleJsonDoesNotInventAMatch)
{
    const char *json =
        "{\"updated\":\"2026-12-04T04:05:00\",\"team\":\"Universidad de Chile\","
        "\"next\":{\"opponent\":\"Unión La Calera\",\"competition\":\"Liga de Primera\","
        "\"kickoff\":\"2026-12-06T18:00:00\"},"
        "\"previous\":{\"opponent\":\"D. Concepción\",\"competition\":\"Liga de Primera\","
        "\"score\":\"5-1\"}}";
    marco_football_t view;
    marco_football_from_json(json, ChileTime(2026, 12, 24, 15, 0), &view);
    EXPECT_EQ(view.status, MARCO_FOOTBALL_STALE);
    EXPECT_EQ(view.opponent[0], '\0');
    ASSERT_EQ(view.count, 1);
    EXPECT_STREQ(view.lines[0], "Sin datos del partido");
}

TEST(MarcoFootball, PastKickoffKeepsPreviousWithoutFakingNext)
{
    const char *json =
        "{\"updated\":\"2026-12-24T12:00:00\",\"next\":null,"
        "\"previous\":{\"opponent\":\"Colo-Colo\",\"competition\":\"Copa Chile\","
        "\"score\":\"1-1\"}}";
    marco_football_t view;
    marco_football_from_json(json, ChileTime(2026, 12, 24, 15, 0), &view);
    EXPECT_EQ(view.status, MARCO_FOOTBALL_NO_NEXT);
    EXPECT_EQ(view.opponent[0], '\0');
    ASSERT_EQ(view.count, 2);
    EXPECT_STREQ(view.lines[0], "Previo: U 1 - 1 Colo-Colo");
    EXPECT_STREQ(view.lines[1], "Copa Chile");
}

TEST(MarcoFootball, PenaltyWinShowsParenthesesAndChampion)
{
    const char *json =
        "{\"updated\":\"2026-12-24T15:00:00\",\"next\":null,"
        "\"previous\":{\"opponent\":\"Colo-Colo\",\"competition\":\"Copa Chile\","
        "\"score\":\"1-1\",\"penalties\":\"3-2\",\"champion\":true}}";
    marco_football_t view;
    marco_football_from_json(json, ChileTime(2026, 12, 24, 16, 0), &view);
    marco_football_fit(&view, NextNameMaxPx(), PrevLineMaxPx());
    EXPECT_EQ(view.status, MARCO_FOOTBALL_NO_NEXT);
    ASSERT_EQ(view.count, 2);
    // Compact Colo-Colo is 429 px; the text column is 416 px, so CC is used.
    EXPECT_STREQ(view.lines[0], "Previo: U 1(3) - 1(2) CC");
    EXPECT_STREQ(view.lines[1], "Copa Chile Campeón");
    EXPECT_LE(marco_text_width(view.lines[0]), PrevLineMaxPx());
    EXPECT_GT(marco_text_width("Previo: U 1(3) - 1(2) Colo-Colo"), PrevLineMaxPx());
}

TEST(MarcoFootball, FullRivalNameStaysWhenItFits)
{
    const char *json =
        "{\"updated\":\"2026-12-24T15:00:00\","
        "\"next\":{\"opponent\":\"Everton\",\"competition\":\"Liga de Primera\","
        "\"kickoff\":\"2026-12-27T18:00:00\"},"
        "\"previous\":{\"opponent\":\"Colo-Colo\",\"competition\":\"Copa Chile\","
        "\"score\":\"1-1\"}}";
    marco_football_t view;
    marco_football_from_json(json, ChileTime(2026, 12, 24, 16, 0), &view);
    marco_football_fit(&view, NextNameMaxPx(), PrevLineMaxPx());
    EXPECT_STREQ(view.opponent, "Everton");
    EXPECT_STREQ(view.lines[0], "Everton");
    EXPECT_STREQ(view.lines[4], "Previo: U 1 - 1 Colo-Colo");
    EXPECT_STREQ(marco_team_diminutive("Universidad Católica"), "UC");
    char fitted[48];
    marco_fit_team_name("Universidad Católica", NextNameMaxPx(), fitted, sizeof(fitted));
    EXPECT_STREQ(fitted, "Universidad Católica");
}

TEST(MarcoFootball, LongRivalUsesOfficialDiminutive)
{
    const char *json =
        "{\"updated\":\"2026-12-24T15:00:00\","
        "\"next\":{\"opponent\":\"Universidad de Concepción\",\"competition\":\"Liga de Primera\","
        "\"kickoff\":\"2026-12-27T18:00:00\"},"
        "\"previous\":{\"opponent\":\"Universidad de Concepción\",\"competition\":\"Copa Chile\","
        "\"score\":\"2-0\"}}";
    marco_football_t view;
    marco_football_from_json(json, ChileTime(2026, 12, 24, 16, 0), &view);
    ASSERT_GT(marco_text_width("Universidad de Concepción"), NextNameMaxPx());
    ASSERT_LE(marco_text_width("Universidad Católica"), NextNameMaxPx());
    marco_football_fit(&view, NextNameMaxPx(), PrevLineMaxPx());
    EXPECT_STREQ(view.opponent, "UDC");
    EXPECT_STREQ(view.lines[0], "UDC");
    EXPECT_STREQ(view.lines[4], "Previo: U 2 - 0 UDC");
    EXPECT_STREQ(marco_team_diminutive("Universidad Católica"), "UC");
    EXPECT_STREQ(marco_team_diminutive("Colo-Colo"), "CC");
    char fitted[48];
    marco_fit_team_name("Universidad de Concepción", 80, fitted, sizeof(fitted));
    EXPECT_STREQ(fitted, "UDC");
}

TEST(MarcoFootball, UnknownLongRivalFallsBackWithoutFailing)
{
    char fitted[48];
    marco_fit_team_name("Club Deportivo Ejemplo Norte", 90, fitted, sizeof(fitted));
    EXPECT_STREQ(fitted, "CDEN");
    EXPECT_LE(marco_text_width(fitted), 90);
}

TEST(MarcoBirthday, WrapsIntoNextMonthAndYear)
{
    const char *json =
        "[{\"name\":\"Ana\",\"month\":12,\"day\":2},"
        "{\"name\":\"Paz\",\"month\":1,\"day\":3},"
        "{\"name\":\"Leo\",\"month\":12,\"day\":28},"
        "{\"name\":\"Nico\",\"month\":12,\"day\":28}]";
    char line[140];
    marco_birthday_line(json, 2026, 12, 24, line, sizeof(line));
    EXPECT_STREQ(line, "Cumple  Leo, Nico  28 dic");

    marco_birthday_line(json, 2026, 12, 29, line, sizeof(line));
    EXPECT_STREQ(line, "Cumple  Paz  3 ene");
}

TEST(MarcoBirthday, SameDayListsEveryoneAndToday)
{
    const char *json =
        "[{\"name\":\"Ana\",\"month\":12,\"day\":24},"
        "{\"name\":\"Sol\",\"month\":12,\"day\":24}]";
    char line[140];
    marco_birthday_line(json, 2026, 12, 24, line, sizeof(line));
    EXPECT_STREQ(line, "Cumple  Ana, Sol  hoy");
}

TEST(MarcoBirthday, EmptyListStaysEmpty)
{
    char line[140];
    marco_birthday_line("[]", 2026, 12, 24, line, sizeof(line));
    EXPECT_STREQ(line, "");
}

TEST(MarcoBirthday, LeapDayWaitsForTheNextLeapYear)
{
    const char *json = "[{\"name\":\"Luz\",\"month\":2,\"day\":29}]";
    char line[140];
    marco_birthday_line(json, 2026, 12, 24, line, sizeof(line));
    EXPECT_STREQ(line, "Cumple  Luz  29 feb");
}

TEST(MarcoFootball, StaleDownloadKeepsAFresherCache)
{
    const char *github =
        "{\"updated\":\"2026-12-04T04:05:00\",\"next\":{\"opponent\":\"Unión La Calera\","
        "\"kickoff\":\"2026-12-06T18:00:00\"}}";
    const char *cache =
        "{\"updated\":\"2026-12-24T15:00:00\",\"next\":null,"
        "\"previous\":{\"opponent\":\"Colo-Colo\",\"competition\":\"Copa Chile\","
        "\"score\":\"1-1\"}}";
    time_t now = ChileTime(2026, 12, 24, 16, 0);
    EXPECT_EQ(marco_football_choose(github, cache, now), cache);
    EXPECT_EQ(marco_football_choose(cache, github, now), cache);
    EXPECT_EQ(marco_football_choose(nullptr, cache, now), cache);
}

TEST(MarcoFootball, FreshDownloadBeatsAnOlderCache)
{
    const char *older =
        "{\"updated\":\"2026-12-20T08:00:00\",\"next\":null,"
        "\"previous\":{\"opponent\":\"Colo-Colo\",\"score\":\"1-1\"}}";
    const char *newer =
        "{\"updated\":\"2026-12-24T15:00:00\",\"next\":null,"
        "\"previous\":{\"opponent\":\"Colo-Colo\",\"score\":\"1-1\"}}";
    time_t now = ChileTime(2026, 12, 24, 16, 0);
    EXPECT_EQ(marco_football_choose(newer, older, now), newer);
}
