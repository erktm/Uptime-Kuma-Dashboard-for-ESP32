#include "ui.h"
#include <lvgl.h>
#include <algorithm>
#include "fonts.h"

static constexpr int WIDTH = 480, HEADER = 60, MARGIN = 8, GAP = 6, ROWS = 4, TILE_H = 57;
static constexpr int MAX_TILES = 8;
static constexpr int PAGE_S = 10, DETAIL_S = 60;
static constexpr int CHART_X = 60, CHART_Y = 136, CHART_H = 108, STEP = 4, MAX_BARS = 100;  // history chart

static lv_color_t color(uint32_t hex) { return lv_color_hex(hex); }
static constexpr uint32_t BACKGROUND = 0x0A0C0D, TILE = 0x171B1D, TILE_DOWN = 0x43171A, TEXT = 0xEDF0EE,
                          MUTED = 0x8E9896, GREEN = 0x3DBB7D, RED = 0xF0484E, YELLOW = 0xEBA937, BLUE = 0x5C93F2,
                          GRAY = 0x4A5250;

static lv_font_t *fSmall, *fName, *fTitle;
static lv_obj_t *homeScreen, *messageScreen, *detailScreen, *header, *title, *subtitle, *clockLabel, *dateLabel;
static lv_obj_t *messageTitle, *messageText;
static lv_obj_t *dHeader, *dName, *dState, *dClock, *dValue[4], *dChart, *dScale, *dFrom, *dTo, *dText;

struct Tile {
  lv_obj_t *box, *stripe, *name, *right, *bottom, *history;
  const Service *service;
};
static Tile tiles[MAX_TILES];

static Snapshot snapshot;
static int page = 0, pages = 1, seconds = 0;
static int detailId = -1;        // open service, -1 = home screen
static uint32_t selected = 0;    // time of the tapped check, 0 = none
static int scale = 10;           // top of the chart in ms
static bool offline() { return snapshot.connection != Connection::OK; }
static time_t now = 0;

static uint32_t statusColor(uint8_t s) {
  switch (s) {
    case UP: return GREEN;
    case DOWN: return RED;
    case RECHECKING: return YELLOW;
    case MAINTENANCE: return BLUE;
    default: return GRAY;
  }
}

static std::string formatTime(time_t t) {
  char b[24];
  struct tm l;
  localtime_r(&t, &l);
  // Add the date to older times, otherwise "since 03:02" is misleading
  strftime(b, sizeof b, now - t > 20 * 3600 ? "%b %d, %H:%M" : "%H:%M", &l);
  return b;
}

static std::string formatPercent(float share) {
  if (share < 0) return "n/a";
  char b[16];
  const int tenths = (int)(share * 1000 + 1e-3f);  // round down: 99.99% must not show up as 100%
  if (tenths >= 1000) return "100%";
  snprintf(b, sizeof b, "%d.%d%%", tenths / 10, tenths % 10);
  return b;
}

static lv_obj_t *makeBox(lv_obj_t *parent, int x, int y, int w, int h, uint32_t f, int radius = 0) {
  lv_obj_t *o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_set_pos(o, x, y);
  lv_obj_set_size(o, w, h);
  lv_obj_set_style_bg_color(o, color(f), 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(o, radius, 0);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
  return o;
}

static lv_obj_t *makeLabel(lv_obj_t *parent, lv_font_t *font, uint32_t f, lv_align_t align, int x, int y) {
  lv_obj_t *l = lv_label_create(parent);
  lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, color(f), 0);
  lv_label_set_text(l, "");
  lv_obj_align(l, align, x, y);
  return l;
}

// One bar per check, newest on the right
static void drawHistory(lv_event_t *e) {
  const Tile *k = (const Tile *)lv_event_get_user_data(e);
  lv_area_t a;
  lv_obj_get_coords((lv_obj_t *)lv_event_get_target(e), &a);
  lv_draw_rect_dsc_t d;
  lv_draw_rect_dsc_init(&d);
  d.radius = 1;
  const int slots = (lv_area_get_width(&a) + 2) / 6;
  const std::vector<Check> &v = k->service->history;
  const int n = std::min<int>(slots, v.size());
  for (int i = 0; i < slots; i++) {
    const int j = i - (slots - n);
    const uint8_t s = j < 0 ? (uint8_t)UNKNOWN : v[v.size() - n + j].status;
    d.bg_color = color(offline() ? GRAY : statusColor(s));
    d.bg_opa = j < 0 ? LV_OPA_40 : LV_OPA_COVER;
    lv_area_t b = {a.x1 + i * 6, a.y1, a.x1 + i * 6 + 3, a.y2};
    lv_draw_rect(lv_event_get_layer(e), &d, &b);
  }
}

static const Service *detailService() {
  for (const Service &d : snapshot.services)
    if (d.id == detailId) return &d;
  return nullptr;
}

// Response time per check, newest on the right. Failed checks use the full height.
static void drawChart(lv_event_t *e) {
  const Service *service = detailService();
  if (!service) return;
  lv_area_t a;
  lv_obj_get_coords((lv_obj_t *)lv_event_get_target(e), &a);
  lv_layer_t *layer = lv_event_get_layer(e);
  lv_draw_rect_dsc_t d;
  lv_draw_rect_dsc_init(&d);
  d.bg_color = color(0x2A3032);
  for (int i = 0; i <= 2; i++) {
    const int y = a.y1 + i * (CHART_H - 1) / 2;
    lv_area_t line = {a.x1, y, a.x2, y};
    lv_draw_rect(layer, &d, &line);
  }
  const std::vector<Check> &v = service->history;
  const int n = std::min<int>(MAX_BARS, v.size());
  for (int i = 0; i < n; i++) {
    const Check &p = v[v.size() - n + i];
    const int x = a.x1 + (MAX_BARS - n + i) * STEP;
    const int h = p.status == UP ? std::clamp(p.ping * CHART_H / scale, 2, CHART_H) : CHART_H;
    const bool dimmed = selected && p.time != selected;
    d.bg_color = color(statusColor(p.status));
    d.bg_opa = dimmed ? LV_OPA_40 : LV_OPA_COVER;
    lv_area_t b = {x, a.y2 - h + 1, x + STEP - 2, a.y2};
    lv_draw_rect(layer, &d, &b);
  }
}

static void buildDetail() {
  detailScreen = makeBox(nullptr, 0, 0, WIDTH, 320, BACKGROUND);
  dHeader = makeBox(detailScreen, 0, 0, WIDTH, HEADER, GRAY);
  lv_obj_t *button = makeBox(dHeader, 8, 8, 100, HEADER - 16, 0x000000, 6);
  lv_obj_set_style_bg_opa(button, LV_OPA_30, 0);
  lv_label_set_text(makeLabel(button, fName, 0xFFFFFF, LV_ALIGN_CENTER, 0, 0), "Back");
  dName = makeLabel(dHeader, fTitle, 0xFFFFFF, LV_ALIGN_TOP_LEFT, 122, 6);
  lv_obj_set_size(dName, 260, 30);
  lv_label_set_long_mode(dName, LV_LABEL_LONG_MODE_DOTS);
  dState = makeLabel(dHeader, fSmall, 0xFFFFFF, LV_ALIGN_TOP_LEFT, 122, 36);
  dClock = makeLabel(dHeader, fTitle, 0xFFFFFF, LV_ALIGN_TOP_RIGHT, -12, 6);

  static const char *names[] = {"Response", "Average", "Maximum", "24 h uptime"};
  for (int i = 0; i < 4; i++) {
    lv_label_set_text(makeLabel(detailScreen, fSmall, MUTED, LV_ALIGN_TOP_LEFT, 12 + i * 118, 70), names[i]);
    dValue[i] = makeLabel(detailScreen, fName, TEXT, LV_ALIGN_TOP_LEFT, 12 + i * 118, 90);
  }
  dScale = makeLabel(detailScreen, fSmall, MUTED, LV_ALIGN_TOP_RIGHT, CHART_X - 8 - WIDTH, CHART_Y - 9);
  lv_label_set_text(makeLabel(detailScreen, fSmall, MUTED, LV_ALIGN_TOP_RIGHT, CHART_X - 8 - WIDTH, CHART_Y + CHART_H - 10), "0");
  dChart = makeBox(detailScreen, CHART_X, CHART_Y, MAX_BARS * STEP, CHART_H, BACKGROUND);
  lv_obj_add_event_cb(dChart, drawChart, LV_EVENT_DRAW_MAIN_END, nullptr);
  dFrom = makeLabel(detailScreen, fSmall, MUTED, LV_ALIGN_TOP_LEFT, CHART_X, CHART_Y + CHART_H + 6);
  dTo = makeLabel(detailScreen, fSmall, MUTED, LV_ALIGN_TOP_RIGHT, CHART_X + MAX_BARS * STEP - WIDTH, CHART_Y + CHART_H + 6);
  dText = makeLabel(detailScreen, fName, TEXT, LV_ALIGN_TOP_LEFT, 12, 286);
  lv_obj_set_size(dText, WIDTH - 24, 24);
  lv_label_set_long_mode(dText, LV_LABEL_LONG_MODE_DOTS);
}

void uiStart() {
  fSmall = lv_tiny_ttf_create_data(font_medium_ttf, font_medium_ttf_len, 15);
  fName = lv_tiny_ttf_create_data(font_medium_ttf, font_medium_ttf_len, 18);
  fTitle = lv_tiny_ttf_create_data(font_bold_ttf, font_bold_ttf_len, 25);

  homeScreen = makeBox(nullptr, 0, 0, WIDTH, 320, BACKGROUND);
  header = makeBox(homeScreen, 0, 0, WIDTH, HEADER, GRAY);
  title = makeLabel(header, fTitle, 0xFFFFFF, LV_ALIGN_TOP_LEFT, 12, 6);
  subtitle = makeLabel(header, fSmall, 0xFFFFFF, LV_ALIGN_TOP_LEFT, 12, 36);
  lv_obj_set_size(subtitle, 360, 20);
  lv_label_set_long_mode(subtitle, LV_LABEL_LONG_MODE_DOTS);
  clockLabel = makeLabel(header, fTitle, 0xFFFFFF, LV_ALIGN_TOP_RIGHT, -12, 6);
  dateLabel = makeLabel(header, fSmall, 0xFFFFFF, LV_ALIGN_TOP_RIGHT, -12, 36);

  for (Tile &k : tiles) {
    k.box = makeBox(homeScreen, 0, 0, 10, TILE_H, TILE, 4);
    k.stripe = makeBox(k.box, 0, 0, 6, TILE_H, GRAY, 3);
    k.name = makeLabel(k.box, fName, TEXT, LV_ALIGN_TOP_LEFT, 16, 6);
    k.right = makeLabel(k.box, fSmall, MUTED, LV_ALIGN_TOP_RIGHT, -10, 9);
    k.bottom = makeLabel(k.box, fSmall, MUTED, LV_ALIGN_TOP_RIGHT, -10, 33);
    k.history = makeBox(k.box, 16, 36, 10, 12, TILE);
    lv_obj_set_style_bg_opa(k.history, LV_OPA_TRANSP, 0);
    lv_obj_add_event_cb(k.history, drawHistory, LV_EVENT_DRAW_MAIN, &k);
  }

  buildDetail();

  messageScreen = makeBox(nullptr, 0, 0, WIDTH, 320, BACKGROUND);
  messageTitle = makeLabel(messageScreen, fTitle, TEXT, LV_ALIGN_TOP_LEFT, 28, 84);
  messageText = makeLabel(messageScreen, fName, MUTED, LV_ALIGN_TOP_LEFT, 28, 126);
  lv_obj_set_width(messageText, WIDTH - 56);
  lv_obj_set_style_text_line_space(messageText, 4, 0);
}

void uiMessage(const char *t, const char *body) {
  lv_label_set_text(messageTitle, t);
  lv_label_set_text(messageText, body);
  lv_screen_load(messageScreen);
}

static int count(Status s) {
  return std::count_if(snapshot.services.begin(), snapshot.services.end(), [s](const Service &d) { return d.status == s; });
}

static void showHeader() {
  const int n = snapshot.services.size(), up = count(UP), down = count(DOWN), pending = count(RECHECKING), maintenance = count(MAINTENANCE);
  char b[64];
  uint32_t f;
  std::string line = snapshot.updated ? "Updated " + formatTime(snapshot.updated) : "";
  if (offline()) {
    f = 0xB8322F;
    snprintf(b, sizeof b, snapshot.connection == Connection::NO_WIFI ? "No WiFi" : "Can't reach Kuma");
    line = snapshot.message + (snapshot.updated ? " since " + formatTime(snapshot.updated) : "");
  } else if (down) {
    f = 0xB8322F;
    if (n == 1) snprintf(b, sizeof b, "Service is down");
    else snprintf(b, sizeof b, "%d of %d down", down, n);
  } else if (pending) {
    f = 0x94640F;
    snprintf(b, sizeof b, "Rechecking %d of %d", pending, n);
  } else if (maintenance) {
    f = 0x2F5DB0;
    snprintf(b, sizeof b, "%d in maintenance", maintenance);
  } else if (up < n) {  // don't count new services without data as up
    f = 0x55605D;
    snprintf(b, sizeof b, "%d of %d up", up, n);
  } else {
    f = 0x1C7049;
    if (n == 1) snprintf(b, sizeof b, "Service is up");
    else snprintf(b, sizeof b, "All %d services are up", n);
  }
  lv_obj_set_style_bg_color(header, color(f), 0);
  lv_label_set_text(title, b);
  lv_label_set_text(subtitle, line.c_str());
}

static void showTiles() {
  const int n = snapshot.services.size();
  const int columns = n <= ROWS ? 1 : 2, perPage = columns * ROWS;
  pages = std::max(1, (n + perPage - 1) / perPage);
  if (page >= pages) page = 0;
  const int w = (WIDTH - 2 * MARGIN - (columns - 1) * MARGIN) / columns;

  for (int i = 0; i < MAX_TILES; i++) {
    Tile &k = tiles[i];
    const int j = page * perPage + i;
    if (i >= perPage || j >= n) {
      lv_obj_add_flag(k.box, LV_OBJ_FLAG_HIDDEN);
      continue;
    }
    const Service &d = snapshot.services[j];
    const bool down = d.status == DOWN && !offline();
    lv_obj_remove_flag(k.box, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_pos(k.box, MARGIN + (i % columns) * (w + MARGIN), HEADER + GAP + (i / columns) * (TILE_H + GAP));
    lv_obj_set_width(k.box, w);
    lv_obj_set_style_bg_color(k.box, color(down ? TILE_DOWN : TILE), 0);
    lv_obj_set_style_opa(k.box, offline() ? LV_OPA_40 : LV_OPA_COVER, 0);  // outdated values fade into the background
    lv_obj_set_style_bg_color(k.stripe, color(offline() ? GRAY : statusColor(d.status)), 0);

    char b[24] = "";
    if (d.status == DOWN) snprintf(b, sizeof b, "DOWN");
    else if (d.status == RECHECKING) snprintf(b, sizeof b, "Pending");
    else if (d.status != MAINTENANCE && d.ping >= 0) snprintf(b, sizeof b, "%d ms", d.ping);
    lv_label_set_text(k.right, b);
    lv_obj_set_style_text_color(k.right, color(d.status == UP || offline() ? MUTED : statusColor(d.status)), 0);

    std::string u;
    if (d.status == DOWN && d.downSince) u = "since " + formatTime(d.downSince);
    else if (d.status == MAINTENANCE) u = "Maintenance";  // too long to fit next to the name
    else if (d.uptime24 >= 0) u = formatPercent(d.uptime24);
    lv_label_set_text(k.bottom, u.c_str());
    lv_obj_set_style_text_color(k.bottom, color(down ? TEXT : MUTED), 0);

    lv_point_t g;
    lv_text_get_size(&g, lv_label_get_text(k.right), fSmall, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    lv_label_set_long_mode(k.name, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_size(k.name, w - 16 - 10 - 8 - g.x, 24);
    lv_label_set_text(k.name, d.name.c_str());

    lv_text_get_size(&g, u.c_str(), fSmall, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    lv_obj_set_width(k.history, w - 16 - 10 - 10 - std::max<int>(g.x, 52));
    k.service = &d;
    lv_obj_invalidate(k.history);
  }
}

static void showDate() {
  char b[32];
  if (pages > 1) {
    snprintf(b, sizeof b, "Page %d/%d", page + 1, pages);
  } else {
    struct tm l;
    localtime_r(&now, &l);
    strftime(b, sizeof b, "%a, %b ", &l);
    snprintf(b + strlen(b), sizeof b - strlen(b), "%d", l.tm_mday);
    if (now < 1700000000) b[0] = 0;  // clock not set yet
  }
  if (strcmp(b, lv_label_get_text(dateLabel))) lv_label_set_text(dateLabel, b);
}

static const char *statusWord(uint8_t s) {
  switch (s) {
    case UP: return "up";
    case DOWN: return "down";
    case RECHECKING: return "being rechecked";
    case MAINTENANCE: return "in maintenance";
    default: return "no data yet";
  }
}

// The line below the chart: the tapped check or the last outage
static std::string historyText(const Service &d) {
  for (const Check &p : d.history)
    if (selected && p.time == selected)
      return formatTime(p.time) + ": " + statusWord(p.status) + (p.ping >= 0 ? ", " + std::to_string(p.ping) + " ms" : "");
  if (d.history.empty()) return "No checks yet";
  int to = (int)d.history.size() - 1;
  while (to >= 0 && d.history[to].status != DOWN) to--;
  if (to < 0) return "No outage since " + formatTime(d.history[0].time);
  int from = to;
  while (from > 0 && d.history[from - 1].status == DOWN) from--;
  if (to == (int)d.history.size() - 1) return "Down since " + formatTime(d.history[from].time);
  return "Last outage: " + formatTime(d.history[from].time) + " to " + formatTime(d.history[to + 1].time);
}

static void showDetail() {
  const Service &d = *detailService();
  static const uint32_t headerColors[] = {0xB8322F, 0x1C7049, 0x94640F, 0x2F5DB0};
  lv_obj_set_style_bg_color(dHeader, color(d.status <= MAINTENANCE ? headerColors[d.status] : 0x55605D), 0);
  lv_label_set_text(dName, d.name.c_str());
  std::string word = statusWord(d.status);
  word[0] = toupper(word[0]);
  lv_label_set_text(dState, (word + ", updated " + formatTime(snapshot.updated)).c_str());

  int sum = 0, samples = 0, high = 0;
  for (const Check &p : d.history)
    if (p.status == UP && p.ping >= 0) { sum += p.ping; samples++; high = std::max<int>(high, p.ping); }
  auto ms = [](int value) { return value < 0 ? std::string("n/a") : std::to_string(value) + " ms"; };
  lv_label_set_text(dValue[0], ms(d.ping).c_str());
  lv_label_set_text(dValue[1], ms(samples ? (sum + samples / 2) / samples : -1).c_str());
  lv_label_set_text(dValue[2], ms(samples ? high : -1).c_str());
  lv_label_set_text(dValue[3], formatPercent(d.uptime24).c_str());

  scale = 10;  // next round number out of 10, 20, 50, 100, 200, ...
  for (int i = 0; scale < high; i++) scale = i % 3 == 1 ? scale / 2 * 5 : scale * 2;
  lv_label_set_text(dScale, std::to_string(scale).c_str());

  const int n = d.history.size();
  lv_label_set_text(dTo, n ? formatTime(d.history.back().time).c_str() : "");
  lv_label_set_text(dFrom, n >= 30 ? formatTime(d.history[0].time).c_str() : "");  // otherwise there is not enough room
  lv_obj_set_x(dFrom, CHART_X + (MAX_BARS - n) * STEP);
  lv_label_set_text(dText, historyText(d).c_str());
  lv_obj_invalidate(dChart);
}

static void showHome() {
  detailId = -1;
  seconds = 0;
  if (lv_screen_active() != homeScreen) lv_screen_load(homeScreen);
}

void uiUpdate(const Snapshot &fresh) {
  const bool hadAlert = uiAlert();
  snapshot = fresh;
  // Services that are down come first, the rest keeps the order of the status page
  auto rank = [](const Service &d) { return d.status == DOWN ? 0 : d.status == RECHECKING ? 1 : 2; };
  std::stable_sort(snapshot.services.begin(), snapshot.services.end(),
                   [&](const Service &a, const Service &b) { return rank(a) < rank(b); });
  showHeader();
  showTiles();
  showDate();
  // A new outage brings the home screen back
  if (detailService() && !offline() && (hadAlert || !uiAlert())) showDetail();
  else showHome();
}

static void nextPage() {
  seconds = 0;
  if (pages < 2) return;
  page = (page + 1) % pages;
  showTiles();
  showDate();
}

void uiTap(int x, int y) {
  if (lv_screen_active() == detailScreen) {
    seconds = 0;
    if (y < HEADER + 8) return showHome();  // the whole header, the button alone is small
    const Service *d = detailService();
    const int n = std::min<int>(MAX_BARS, d->history.size());
    const int i = (x - CHART_X) / STEP - (MAX_BARS - n);
    const bool onBar = y >= CHART_Y - 8 && y < CHART_Y + CHART_H + 8 && i >= 0 && i < n;
    selected = onBar ? d->history[d->history.size() - n + i].time : 0;
    return showDetail();
  }
  if (lv_screen_active() != homeScreen) return;
  lv_obj_update_layout(homeScreen);  // otherwise the positions from the last drawing are used
  for (const Tile &k : tiles) {
    lv_area_t a;
    lv_obj_get_coords(k.box, &a);
    if (lv_obj_has_flag(k.box, LV_OBJ_FLAG_HIDDEN) || x < a.x1 || x > a.x2 || y < a.y1 || y > a.y2) continue;
    if (offline()) return;  // without a connection the values would be outdated
    detailId = k.service->id;
    selected = 0;
    seconds = 0;
    showDetail();
    lv_screen_load(detailScreen);
    return;
  }
  nextPage();
}

int uiOpenService() { return detailId; }

bool uiAlert() { return offline() || count(DOWN) > 0; }

void uiClock(time_t t) {
  now = t;
  char b[8] = "";
  struct tm l;
  localtime_r(&t, &l);
  if (t > 1700000000) strftime(b, sizeof b, "%H:%M", &l);
  if (strcmp(b, lv_label_get_text(clockLabel))) {
    lv_label_set_text(clockLabel, b);
    lv_label_set_text(dClock, b);
  }
  showDate();
  if (lv_screen_active() == detailScreen) {
    if (++seconds >= DETAIL_S) showHome();  // a detail view should never stay open in the rack
    return;
  }
  if (++seconds < PAGE_S) return;
  // During an outage page 1 stays on screen, because that is where the affected services are
  if (uiAlert()) {
    seconds = 0;
    if (page) { page = 0; showTiles(); showDate(); }
  } else {
    nextPage();
  }
}
