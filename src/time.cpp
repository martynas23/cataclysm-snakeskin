#include <sstream>
#include "settings.h"
#include "time.h"
#include <cmath>
#include "stringfunc.h"

int DAYS_IN_SEASON = 20;

Time::Time()
{
  year = STARTING_YEAR;
  season = SEASON_SPRING;
  day = 0;
  hour = 0;
  minute = 0;
  second = 0;
  turn = 0;
}

Time::~Time()
{
}

Time::Time(const Time& copy)
{
  second = copy.second;
  minute = copy.minute;
  hour   = copy.hour;
  day    = copy.day;
  season = copy.season;
  year   = copy.year;
  turn   = copy.turn;
}

Time::Time(int _second, int _minute, int _hour, int _day, Season _season,
           int _year)
{
  second = _second;
  minute = _minute;
  hour   = _hour;
  day    = _day;
  season = _season;
  year   = _year;
  set_turn_from_date();
}

Time::Time(int _turn)
{
  turn = _turn;
  set_date_from_turn();
}

bool Time::operator==(const Time& other) const
{
  return turn == other.turn;
}

bool Time::operator!=(const Time& other) const
{
  return !(*this == other);
}

bool Time::operator<(const Time& other) const
{
  Time tmp_left = *this, tmp_right = other;
  tmp_left.standardize();
  tmp_right.standardize();
  return (tmp_left.get_turn() < tmp_right.get_turn());
}

bool Time::operator<(const int& other) const
{
  Time tmp_left = *this;
  tmp_left.standardize();
  return (tmp_left.get_turn() < other);
}

bool Time::operator>(const Time& other) const
{
  Time tmp_left = *this, tmp_right = other;
  tmp_left.standardize();
  tmp_right.standardize();
  return (tmp_left.get_turn() > tmp_right.get_turn());
}

bool Time::operator>(const int& other) const
{
  Time tmp_left = *this;
  tmp_left.standardize();
  return (tmp_left.get_turn() > other);
}

bool Time::operator<=(const Time& other) const
{
  return !(*this > other);
}

bool Time::operator<=(const int& other) const
{
  return !(*this > other);
}

bool Time::operator>=(const Time& other) const
{
  return !(*this < other);
}

bool Time::operator>=(const int& other) const
{
  return !(*this < other);
}

Time& Time::operator=(const Time& rhs)
{
  second = rhs.second;
  minute = rhs.minute;
  hour   = rhs.hour;
  day    = rhs.day;
  season = rhs.season;
  year   = rhs.year;
  turn   = rhs.turn;

  return *this;
}

Time& Time::operator+=(const Time& rhs)
{
  second += rhs.second;
  minute += rhs.minute;
  hour   += rhs.hour;
  day    += rhs.day;
  year   += rhs.year;
  turn   += rhs.turn;

  int tmpseason = int(season) + int(rhs.season);
  while (tmpseason >= 4) {
    tmpseason -= 4;
    year++;
  }
  season = Season(tmpseason);

  standardize();
  return *this;
}

Time& Time::operator+=(const int& rhs)
{
  set_turn_from_date();
  turn += rhs;
  set_date_from_turn();
  return *this;
}

Time& Time::operator-=(const Time& rhs)
{
  second -= rhs.second;
  minute -= rhs.minute;
  hour   -= rhs.hour;
  day    -= rhs.day;
  year   -= rhs.year;
  turn   -= rhs.turn;

  int tmpseason = int(season) - int(rhs.season);
  while (tmpseason < 0) {
    tmpseason += 4;
    year--;
  }
  season = Season(tmpseason);

  standardize();
  return *this;
}

Time& Time::operator-=(const int& rhs)
{
  set_turn_from_date();
  turn -= rhs;
  set_date_from_turn();
  return *this;
}

Time::operator int() const
{
  return get_turn();
}

int Time::get_turn() const
{
  return turn;
}

int Time::get_second()
{
  if (second < 0 || second >= 60) {
    standardize();
  }
  return second;
}

int Time::get_minute()
{
  if (minute < 0 || minute >= 60) {
    standardize();
  }
  return minute;
}

int Time::get_hour()
{
  if (hour < 0 || hour >= 24) {
    standardize();
  }
  return hour;
}

int Time::get_day()
{
  if (day < 0 || day >= DAYS_IN_SEASON) {
    standardize();
  }
  return day;
}

Season Time::get_season() const
{
  return season;
}

int Time::get_year() const
{
  return year;
}

Moon_phase Time::get_moon_phase() const
{
  int ret = day * 4 / DAYS_IN_SEASON;       // a season needn't divide by four
  return Moon_phase(ret < 0 ? 0 : ret > 3 ? 3 : ret);
}

// Snakeskin: day length by the day of the year (4 seasons of DAYS_IN_SEASON)
static int day_length_minutes(int season, int day)
{
  float year_len = 4.0f * DAYS_IN_SEASON;
  float d = season * DAYS_IN_SEASON + day + 0.5f;
// longest at midsummer (a season and a half in), shortest at midwinter
  float phase = 2.0f * 3.14159265f * (d - DAYS_IN_SEASON * 0.5f) / year_len;
  return (int)(60.0f * (12.0f + 4.5f * sinf(phase)));
}

int Time::sunrise_minute() const
{
  return 12 * 60 + 30 - day_length_minutes(season, day) / 2;
}

int Time::sunset_minute() const
{
  return 12 * 60 + 30 + day_length_minutes(season, day) / 2;
}

int Time::get_sunrise() const
{
  return sunrise_minute() / 60;
}

int Time::get_sunset() const
{
  return sunset_minute() / 60;
}

// Twilight: 40 minutes either side of sunrise and sunset
float Time::daylight() const
{
  int now = hour * 60 + minute;
  int rise = sunrise_minute(), set = sunset_minute();
  float a = (now - (rise - 40)) / 80.0f;
  float b = ((set + 40) - now) / 80.0f;
  float f = a < b ? a : b;
  return f < 0 ? 0 : f > 1 ? 1 : f;
}

bool Time::people_asleep() const
{
  int now = hour * 60 + minute;
  return now < sunrise_minute() - 20 || now > sunset_minute() + 60;
}

std::string Time::get_text(bool twentyfour)
{
  if (SETTINGS.opt[OPT_CLOCK] == 1) twentyfour = true;
  std::stringstream ret;
  int hour_output = hour;
  std::string period;
  if (!twentyfour) {
    period = " AM";
    if (hour == 0) {
      hour_output = 12;
    } else if (hour == 12) {
      period = " PM";
    } else if (hour > 12) {
      hour_output -= 12;
      period = " PM";
    }
  }
  ret << season_name(season) << " " << year << ", Day " << day + 1 <<
         ", " << hour_output << ":";
  if (minute < 10) {
    ret << "0";
  }
  ret << minute << period;

  return ret.str();
}

/* TODO:  Don't hardcode these values.  At least use a #define...
 *        Also, base them on weather.
 */
int Time::get_light_level()
{
  int night_level;
  int day_level = DAY_LIGHT;
  switch (get_moon_phase()) {
    case MOON_NEW:    night_level = 3; break;   // Snakeskin: starlight on
    case MOON_WAXING: night_level = 4; break;   // the water; still dark
    case MOON_FULL:   night_level = 7; break;
    case MOON_WANING: night_level = 4; break;
  }
  float f = daylight();
  return night_level + (int)((day_level - night_level) * f);
}

void Time::increment()
{
  turn++;
  second += SECONDS_IN_TURN;
  standardize();
}

void Time::standardize()
{
  int tmpseason = season;

  if (second >= 60) {
    minute += second / 60;
    second %= 60;
  } else if (second < 0 && (minute > 0 || hour > 0 || day > 0 ||
                            tmpseason > 0 || year > 0)) {
    minute += second / 60 - 1;
    second = 60 + (second % 60);
  }

  if (minute >= 60) {
    hour += minute / 60;
    minute %= 60;
  } else if (minute < 0 && (hour > 0 || day > 0 || tmpseason > 0 ||
                            year > 0)) {
    hour += minute / 60 - 1;
    minute = 60 + (minute % 60);
  }

  if (hour >= 24) {
    day += hour / 24;
    hour %= 24;
  } else if (hour < 0 && (day > 0 || tmpseason > 0 || year > 0)) {
    day += hour / 24 - 1;
    hour = 24 + (hour % 24);
  }

  if (day >= DAYS_IN_SEASON) {
    tmpseason += day / DAYS_IN_SEASON;
    day %= DAYS_IN_SEASON;
  } else if (day < 0 && ( tmpseason > 0 || year > 0)) {
    tmpseason += day / DAYS_IN_SEASON - 1;
    day = DAYS_IN_SEASON + (day % DAYS_IN_SEASON);
  }

  if (tmpseason >= 4) {
    year += tmpseason / 4;
    tmpseason %= 4;
  } else if (tmpseason < 0 && year > 0) {
    year += tmpseason / 4 - 1;
    tmpseason = 4 + (tmpseason % 4);
  }

  season = Season(tmpseason);

  set_turn_from_date();
}

int TIME_BASE_YEAR = STARTING_YEAR;

void Time::set_date_from_turn()
{
  second = turn * SECONDS_IN_TURN;
  minute = 0;
  hour   = 0;
  day    = 0;
  season = SEASON_SPRING;
  year   = TIME_BASE_YEAR;

// Standardize turns lots of seconds to minutes, lots of minutes to hours, etc.
  standardize();
}

void Time::set_turn_from_date()
{
  turn = second / SECONDS_IN_TURN;
  turn += (60 * minute) / SECONDS_IN_TURN;
  turn += (3600 * hour) / SECONDS_IN_TURN;
  turn += (86400 * day) / SECONDS_IN_TURN;
  turn += (86400 * DAYS_IN_SEASON * season) / SECONDS_IN_TURN;
// Snakeskin: whole years since STARTING_YEAR (this line counted the season a
// second time, so the turn jumped by months at the first change of season -
// every deadline passed at once - and the year then crept forward)
  turn += (345600 * DAYS_IN_SEASON * (year - TIME_BASE_YEAR)) / SECONDS_IN_TURN;
}

Season lookup_season(std::string name)
{
  name = no_caps(name);
  name = trim(name);
  for (int i = 0; i < 4; i++) {
    Season ret = Season(i);
    if ( no_caps( season_name(ret) ) == name ) {
      return ret;
    }
  }
  return SEASON_SPRING;
}

std::string season_name(Season season)
{
  switch (season) {
    case SEASON_SPRING: return "Spring";
    case SEASON_SUMMER: return "Summer";
    case SEASON_AUTUMN: return "Autumn";
    case SEASON_WINTER: return "Winter";
    default:            return "BUG - Mystery season";
  }
  return "BUG - Escaped season_name switch";
}

// Snakeskin: save/load
std::string Time::save_data()
{
  std::stringstream ret;
  ret << year << " " << int(season) << " " << day << " " << hour << " " <<
         minute << " " << second << " " << turn;
  return ret.str();
}

void Time::load_data(std::istream& data)
{
  int s;
  data >> year >> s >> day >> hour >> minute >> second >> turn;
  season = Season(s);
}
