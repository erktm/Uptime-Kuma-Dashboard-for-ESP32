#include "ui.h"
#include <lvgl.h>
#include <algorithm>
#include "fonts.h"

static constexpr int BREITE = 480, KOPF = 60, RAND = 8, LUECKE = 6, ZEILEN = 4, KACHEL_H = 57;
static constexpr int MAX_KACHELN = 8;
static constexpr int BLAETTERN_S = 10, DETAIL_S = 60;
static constexpr int DIA_X = 60, DIA_Y = 136, DIA_H = 108, SCHRITT = 4, MAX_BALKEN = 100;  // Diagramm der Historie

static lv_color_t farbe(uint32_t hex) { return lv_color_hex(hex); }
static constexpr uint32_t GRUND = 0x0A0C0D, KACHEL = 0x171B1D, KACHEL_AUS = 0x43171A, TEXT = 0xEDF0EE,
                          LEISE = 0x8E9896, GRUEN = 0x3DBB7D, ROT = 0xF0484E, GELB = 0xEBA937, BLAU = 0x5C93F2,
                          GRAU = 0x4A5250;

static lv_font_t *fKlein, *fName, *fTitel;
static lv_obj_t *seiteLage, *seiteMeldung, *seiteDetail, *kopf, *titel, *unterzeile, *uhr, *nebenUhr;
static lv_obj_t *meldungTitel, *meldungText;
static lv_obj_t *dKopf, *dName, *dZustand, *dUhr, *dWert[4], *dDiagramm, *dSkala, *dVon, *dBis, *dText;

struct Kachel {
  lv_obj_t *box, *streifen, *name, *rechts, *unten, *verlauf;
  const Dienst *dienst;
};
static Kachel kacheln[MAX_KACHELN];

static Lage lage;
static int seite = 0, seiten = 1, sekunden = 0;
static int detailId = -1;        // geoeffneter Dienst, -1 = Homebildschirm
static uint32_t gewaehlt = 0;    // Zeitpunkt der angetippten Pruefung, 0 = keine
static int skala = 10;           // obere Kante des Diagramms in ms
static bool offline() { return lage.verbindung != Verbindung::OK; }
static time_t jetzt = 0;

static uint32_t statusFarbe(uint8_t s) {
  switch (s) {
    case AN: return GRUEN;
    case AUS: return ROT;
    case PRUEFT: return GELB;
    case WARTUNG: return BLAU;
    default: return GRAU;
  }
}

static std::string uhrzeit(time_t t) {
  char b[24];
  struct tm l;
  localtime_r(&t, &l);
  // Aeltere Zeitpunkte mit Datum, sonst liest sich "seit 03:02" falsch
  strftime(b, sizeof b, jetzt - t > 20 * 3600 ? "%d.%m. %H:%M" : "%H:%M", &l);
  return b;
}

static std::string prozent(float anteil) {
  if (anteil < 0) return "keine";
  char b[16];
  const int zehntel = (int)(anteil * 1000 + 1e-3f);  // abrunden: 99,99 % soll nicht als 100 % erscheinen
  if (zehntel >= 1000) return "100 %";
  snprintf(b, sizeof b, "%d,%d %%", zehntel / 10, zehntel % 10);
  return b;
}

static lv_obj_t *flaeche(lv_obj_t *eltern, int x, int y, int w, int h, uint32_t f, int radius = 0) {
  lv_obj_t *o = lv_obj_create(eltern);
  lv_obj_remove_style_all(o);
  lv_obj_set_pos(o, x, y);
  lv_obj_set_size(o, w, h);
  lv_obj_set_style_bg_color(o, farbe(f), 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(o, radius, 0);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
  return o;
}

static lv_obj_t *text(lv_obj_t *eltern, lv_font_t *font, uint32_t f, lv_align_t ausrichtung, int x, int y) {
  lv_obj_t *l = lv_label_create(eltern);
  lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, farbe(f), 0);
  lv_label_set_text(l, "");
  lv_obj_align(l, ausrichtung, x, y);
  return l;
}

// Ein Balken je Pruefung, neueste rechts
static void zeichneVerlauf(lv_event_t *e) {
  const Kachel *k = (const Kachel *)lv_event_get_user_data(e);
  lv_area_t a;
  lv_obj_get_coords((lv_obj_t *)lv_event_get_target(e), &a);
  lv_draw_rect_dsc_t d;
  lv_draw_rect_dsc_init(&d);
  d.radius = 1;
  const int platz = (lv_area_get_width(&a) + 2) / 6;
  const std::vector<Pruefung> &v = k->dienst->verlauf;
  const int n = std::min<int>(platz, v.size());
  for (int i = 0; i < platz; i++) {
    const int j = i - (platz - n);
    const uint8_t s = j < 0 ? (uint8_t)UNBEKANNT : v[v.size() - n + j].status;
    d.bg_color = farbe(offline() ? GRAU : statusFarbe(s));
    d.bg_opa = j < 0 ? LV_OPA_40 : LV_OPA_COVER;
    lv_area_t b = {a.x1 + i * 6, a.y1, a.x1 + i * 6 + 3, a.y2};
    lv_draw_rect(lv_event_get_layer(e), &d, &b);
  }
}

static const Dienst *detailDienst() {
  for (const Dienst &d : lage.dienste)
    if (d.id == detailId) return &d;
  return nullptr;
}

// Antwortzeit je Pruefung, neueste rechts. Fehlschlaege gehen ueber die ganze Hoehe.
static void zeichneDiagramm(lv_event_t *e) {
  const Dienst *dienst = detailDienst();
  if (!dienst) return;
  lv_area_t a;
  lv_obj_get_coords((lv_obj_t *)lv_event_get_target(e), &a);
  lv_layer_t *ebene = lv_event_get_layer(e);
  lv_draw_rect_dsc_t d;
  lv_draw_rect_dsc_init(&d);
  d.bg_color = farbe(0x2A3032);
  for (int i = 0; i <= 2; i++) {
    const int y = a.y1 + i * (DIA_H - 1) / 2;
    lv_area_t linie = {a.x1, y, a.x2, y};
    lv_draw_rect(ebene, &d, &linie);
  }
  const std::vector<Pruefung> &v = dienst->verlauf;
  const int n = std::min<int>(MAX_BALKEN, v.size());
  for (int i = 0; i < n; i++) {
    const Pruefung &p = v[v.size() - n + i];
    const int x = a.x1 + (MAX_BALKEN - n + i) * SCHRITT;
    const int h = p.status == AN ? std::clamp(p.ping * DIA_H / skala, 2, DIA_H) : DIA_H;
    const bool matt = gewaehlt && p.zeit != gewaehlt;
    d.bg_color = farbe(statusFarbe(p.status));
    d.bg_opa = matt ? LV_OPA_40 : LV_OPA_COVER;
    lv_area_t b = {x, a.y2 - h + 1, x + SCHRITT - 2, a.y2};
    lv_draw_rect(ebene, &d, &b);
  }
}

static void baueDetail() {
  seiteDetail = flaeche(nullptr, 0, 0, BREITE, 320, GRUND);
  dKopf = flaeche(seiteDetail, 0, 0, BREITE, KOPF, GRAU);
  lv_obj_t *knopf = flaeche(dKopf, 8, 8, 100, KOPF - 16, 0x000000, 6);
  lv_obj_set_style_bg_opa(knopf, LV_OPA_30, 0);
  lv_label_set_text(text(knopf, fName, 0xFFFFFF, LV_ALIGN_CENTER, 0, 0), "Zurück");
  dName = text(dKopf, fTitel, 0xFFFFFF, LV_ALIGN_TOP_LEFT, 122, 6);
  lv_obj_set_size(dName, 260, 30);
  lv_label_set_long_mode(dName, LV_LABEL_LONG_MODE_DOTS);
  dZustand = text(dKopf, fKlein, 0xFFFFFF, LV_ALIGN_TOP_LEFT, 122, 36);
  dUhr = text(dKopf, fTitel, 0xFFFFFF, LV_ALIGN_TOP_RIGHT, -12, 6);

  static const char *namen[] = {"Antwortzeit", "Mittelwert", "Höchstwert", "24 h online"};
  for (int i = 0; i < 4; i++) {
    lv_label_set_text(text(seiteDetail, fKlein, LEISE, LV_ALIGN_TOP_LEFT, 12 + i * 118, 70), namen[i]);
    dWert[i] = text(seiteDetail, fName, TEXT, LV_ALIGN_TOP_LEFT, 12 + i * 118, 90);
  }
  dSkala = text(seiteDetail, fKlein, LEISE, LV_ALIGN_TOP_RIGHT, DIA_X - 8 - BREITE, DIA_Y - 9);
  lv_label_set_text(text(seiteDetail, fKlein, LEISE, LV_ALIGN_TOP_RIGHT, DIA_X - 8 - BREITE, DIA_Y + DIA_H - 10), "0");
  dDiagramm = flaeche(seiteDetail, DIA_X, DIA_Y, MAX_BALKEN * SCHRITT, DIA_H, GRUND);
  lv_obj_add_event_cb(dDiagramm, zeichneDiagramm, LV_EVENT_DRAW_MAIN_END, nullptr);
  dVon = text(seiteDetail, fKlein, LEISE, LV_ALIGN_TOP_LEFT, DIA_X, DIA_Y + DIA_H + 6);
  dBis = text(seiteDetail, fKlein, LEISE, LV_ALIGN_TOP_RIGHT, DIA_X + MAX_BALKEN * SCHRITT - BREITE, DIA_Y + DIA_H + 6);
  dText = text(seiteDetail, fName, TEXT, LV_ALIGN_TOP_LEFT, 12, 286);
  lv_obj_set_size(dText, BREITE - 24, 24);
  lv_label_set_long_mode(dText, LV_LABEL_LONG_MODE_DOTS);
}

void uiStart() {
  fKlein = lv_tiny_ttf_create_data(font_medium_ttf, font_medium_ttf_len, 15);
  fName = lv_tiny_ttf_create_data(font_medium_ttf, font_medium_ttf_len, 18);
  fTitel = lv_tiny_ttf_create_data(font_bold_ttf, font_bold_ttf_len, 25);

  seiteLage = flaeche(nullptr, 0, 0, BREITE, 320, GRUND);
  kopf = flaeche(seiteLage, 0, 0, BREITE, KOPF, GRAU);
  titel = text(kopf, fTitel, 0xFFFFFF, LV_ALIGN_TOP_LEFT, 12, 6);
  unterzeile = text(kopf, fKlein, 0xFFFFFF, LV_ALIGN_TOP_LEFT, 12, 36);
  lv_obj_set_size(unterzeile, 360, 20);
  lv_label_set_long_mode(unterzeile, LV_LABEL_LONG_MODE_DOTS);
  uhr = text(kopf, fTitel, 0xFFFFFF, LV_ALIGN_TOP_RIGHT, -12, 6);
  nebenUhr = text(kopf, fKlein, 0xFFFFFF, LV_ALIGN_TOP_RIGHT, -12, 36);

  for (Kachel &k : kacheln) {
    k.box = flaeche(seiteLage, 0, 0, 10, KACHEL_H, KACHEL, 4);
    k.streifen = flaeche(k.box, 0, 0, 6, KACHEL_H, GRAU, 3);
    k.name = text(k.box, fName, TEXT, LV_ALIGN_TOP_LEFT, 16, 6);
    k.rechts = text(k.box, fKlein, LEISE, LV_ALIGN_TOP_RIGHT, -10, 9);
    k.unten = text(k.box, fKlein, LEISE, LV_ALIGN_TOP_RIGHT, -10, 33);
    k.verlauf = flaeche(k.box, 16, 36, 10, 12, KACHEL);
    lv_obj_set_style_bg_opa(k.verlauf, LV_OPA_TRANSP, 0);
    lv_obj_add_event_cb(k.verlauf, zeichneVerlauf, LV_EVENT_DRAW_MAIN, &k);
  }

  baueDetail();

  seiteMeldung = flaeche(nullptr, 0, 0, BREITE, 320, GRUND);
  meldungTitel = text(seiteMeldung, fTitel, TEXT, LV_ALIGN_TOP_LEFT, 28, 84);
  meldungText = text(seiteMeldung, fName, LEISE, LV_ALIGN_TOP_LEFT, 28, 126);
  lv_obj_set_width(meldungText, BREITE - 56);
  lv_obj_set_style_text_line_space(meldungText, 4, 0);
}

void uiMeldung(const char *t, const char *inhalt) {
  lv_label_set_text(meldungTitel, t);
  lv_label_set_text(meldungText, inhalt);
  lv_screen_load(seiteMeldung);
}

static int zaehle(Status s) {
  return std::count_if(lage.dienste.begin(), lage.dienste.end(), [s](const Dienst &d) { return d.status == s; });
}

static void zeigeKopf() {
  const int n = lage.dienste.size(), an = zaehle(AN), aus = zaehle(AUS), prueft = zaehle(PRUEFT), wartung = zaehle(WARTUNG);
  char b[64];
  uint32_t f;
  std::string zeile = lage.stand ? "Stand " + uhrzeit(lage.stand) : "";
  if (offline()) {
    f = 0xB8322F;
    snprintf(b, sizeof b, lage.verbindung == Verbindung::KEIN_WLAN ? "Kein WLAN" : "Kuma nicht erreichbar");
    zeile = lage.hinweis + (lage.stand ? ", Stand " + uhrzeit(lage.stand) : "");
  } else if (aus) {
    f = 0xB8322F;
    if (n == 1) snprintf(b, sizeof b, "Dienst gestört");
    else snprintf(b, sizeof b, "%d von %d gestört", aus, n);
  } else if (prueft) {
    f = 0x94640F;
    snprintf(b, sizeof b, "%d wird erneut geprüft", prueft);
  } else if (wartung) {
    f = 0x2F5DB0;
    snprintf(b, sizeof b, "%d in Wartung", wartung);
  } else if (an < n) {  // neue Dienste ohne Messwert nicht als laufend zaehlen
    f = 0x55605D;
    snprintf(b, sizeof b, "%d von %d laufen", an, n);
  } else {
    f = 0x1C7049;
    if (n == 1) snprintf(b, sizeof b, "Dienst läuft");
    else snprintf(b, sizeof b, "Alle %d Dienste laufen", n);
  }
  lv_obj_set_style_bg_color(kopf, farbe(f), 0);
  lv_label_set_text(titel, b);
  lv_label_set_text(unterzeile, zeile.c_str());
}

static void zeigeKacheln() {
  const int n = lage.dienste.size();
  const int spalten = n <= ZEILEN ? 1 : 2, proSeite = spalten * ZEILEN;
  seiten = std::max(1, (n + proSeite - 1) / proSeite);
  if (seite >= seiten) seite = 0;
  const int w = (BREITE - 2 * RAND - (spalten - 1) * RAND) / spalten;

  for (int i = 0; i < MAX_KACHELN; i++) {
    Kachel &k = kacheln[i];
    const int j = seite * proSeite + i;
    if (i >= proSeite || j >= n) {
      lv_obj_add_flag(k.box, LV_OBJ_FLAG_HIDDEN);
      continue;
    }
    const Dienst &d = lage.dienste[j];
    const bool aus = d.status == AUS && !offline();
    lv_obj_remove_flag(k.box, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_pos(k.box, RAND + (i % spalten) * (w + RAND), KOPF + LUECKE + (i / spalten) * (KACHEL_H + LUECKE));
    lv_obj_set_width(k.box, w);
    lv_obj_set_style_bg_color(k.box, farbe(aus ? KACHEL_AUS : KACHEL), 0);
    lv_obj_set_style_opa(k.box, offline() ? LV_OPA_40 : LV_OPA_COVER, 0);  // veraltete Werte treten zurueck
    lv_obj_set_style_bg_color(k.streifen, farbe(offline() ? GRAU : statusFarbe(d.status)), 0);

    char b[24] = "";
    if (d.status == AUS) snprintf(b, sizeof b, "AUS");
    else if (d.status == PRUEFT) snprintf(b, sizeof b, "Prüft");
    else if (d.status == WARTUNG) snprintf(b, sizeof b, "Wartung");
    else if (d.ping >= 0) snprintf(b, sizeof b, "%d ms", d.ping);
    lv_label_set_text(k.rechts, b);
    lv_obj_set_style_text_color(k.rechts, farbe(d.status == AN || offline() ? LEISE : statusFarbe(d.status)), 0);

    std::string u;
    if (d.status == AUS && d.gestoertSeit) u = "seit " + uhrzeit(d.gestoertSeit);
    else if (d.verfuegbar24 >= 0) {
      u = prozent(d.verfuegbar24);
    }
    lv_label_set_text(k.unten, u.c_str());
    lv_obj_set_style_text_color(k.unten, farbe(aus ? TEXT : LEISE), 0);

    lv_point_t g;
    lv_text_get_size(&g, lv_label_get_text(k.rechts), fKlein, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    lv_label_set_long_mode(k.name, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_size(k.name, w - 16 - 10 - 8 - g.x, 24);
    lv_label_set_text(k.name, d.name.c_str());

    lv_text_get_size(&g, u.c_str(), fKlein, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    lv_obj_set_width(k.verlauf, w - 16 - 10 - 10 - std::max<int>(g.x, 52));
    k.dienst = &d;
    lv_obj_invalidate(k.verlauf);
  }
}

static void zeigeNebenUhr() {
  char b[32];
  if (seiten > 1) {
    snprintf(b, sizeof b, "Seite %d/%d", seite + 1, seiten);
  } else {
    static const char *tage[] = {"So", "Mo", "Di", "Mi", "Do", "Fr", "Sa"};
    struct tm l;
    localtime_r(&jetzt, &l);
    snprintf(b, sizeof b, "%s, %d.%d.", tage[l.tm_wday], l.tm_mday, l.tm_mon + 1);
    if (jetzt < 1700000000) b[0] = 0;  // Uhr noch nicht gestellt
  }
  if (strcmp(b, lv_label_get_text(nebenUhr))) lv_label_set_text(nebenUhr, b);
}

static const char *statusWort(uint8_t s) {
  switch (s) {
    case AN: return "läuft";
    case AUS: return "gestört";
    case PRUEFT: return "wird erneut geprüft";
    case WARTUNG: return "in Wartung";
    default: return "ohne Messwert";
  }
}

// Eine Zeile unter dem Diagramm: die angetippte Pruefung oder die letzte Stoerung
static std::string verlaufText(const Dienst &d) {
  for (const Pruefung &p : d.verlauf)
    if (gewaehlt && p.zeit == gewaehlt)
      return uhrzeit(p.zeit) + " Uhr: " + statusWort(p.status) + (p.ping >= 0 ? ", " + std::to_string(p.ping) + " ms" : "");
  if (d.verlauf.empty()) return "Noch keine Prüfungen";
  int bis = (int)d.verlauf.size() - 1;
  while (bis >= 0 && d.verlauf[bis].status != AUS) bis--;
  if (bis < 0) return "Keine Störung seit " + uhrzeit(d.verlauf[0].zeit) + " Uhr";
  int von = bis;
  while (von > 0 && d.verlauf[von - 1].status == AUS) von--;
  if (bis == (int)d.verlauf.size() - 1) return "Gestört seit " + uhrzeit(d.verlauf[von].zeit) + " Uhr";
  return "Letzte Störung: " + uhrzeit(d.verlauf[von].zeit) + " bis " + uhrzeit(d.verlauf[bis + 1].zeit) + " Uhr";
}

static void zeigeDetail() {
  const Dienst &d = *detailDienst();
  static const uint32_t kopfFarben[] = {0xB8322F, 0x1C7049, 0x94640F, 0x2F5DB0};
  lv_obj_set_style_bg_color(dKopf, farbe(d.status <= WARTUNG ? kopfFarben[d.status] : 0x55605D), 0);
  lv_label_set_text(dName, d.name.c_str());
  std::string wort = statusWort(d.status);
  wort[0] = toupper(wort[0]);
  lv_label_set_text(dZustand, (wort + ", Stand " + uhrzeit(lage.stand)).c_str());

  int summe = 0, anzahl = 0, hoch = 0;
  for (const Pruefung &p : d.verlauf)
    if (p.status == AN && p.ping >= 0) { summe += p.ping; anzahl++; hoch = std::max<int>(hoch, p.ping); }
  auto ms = [](int wert) { return wert < 0 ? std::string("keine") : std::to_string(wert) + " ms"; };
  lv_label_set_text(dWert[0], ms(d.ping).c_str());
  lv_label_set_text(dWert[1], ms(anzahl ? (summe + anzahl / 2) / anzahl : -1).c_str());
  lv_label_set_text(dWert[2], ms(anzahl ? hoch : -1).c_str());
  lv_label_set_text(dWert[3], prozent(d.verfuegbar24).c_str());

  skala = 10;  // naechste glatte Zahl aus 10, 20, 50, 100, 200, ...
  for (int i = 0; skala < hoch; i++) skala = i % 3 == 1 ? skala / 2 * 5 : skala * 2;
  lv_label_set_text(dSkala, std::to_string(skala).c_str());

  const int n = d.verlauf.size();
  lv_label_set_text(dBis, n ? uhrzeit(d.verlauf.back().zeit).c_str() : "");
  lv_label_set_text(dVon, n >= 30 ? uhrzeit(d.verlauf[0].zeit).c_str() : "");  // sonst zu eng
  lv_obj_set_x(dVon, DIA_X + (MAX_BALKEN - n) * SCHRITT);
  lv_label_set_text(dText, verlaufText(d).c_str());
  lv_obj_invalidate(dDiagramm);
}

static void zeigeHome() {
  detailId = -1;
  sekunden = 0;
  if (lv_screen_active() != seiteLage) lv_screen_load(seiteLage);
}

void uiLage(const Lage &neu) {
  const bool warStoerung = uiStoerung();
  lage = neu;
  // Gestoertes nach vorn, sonst die Reihenfolge der Statusseite
  auto rang = [](const Dienst &d) { return d.status == AUS ? 0 : d.status == PRUEFT ? 1 : 2; };
  std::stable_sort(lage.dienste.begin(), lage.dienste.end(),
                   [&](const Dienst &a, const Dienst &b) { return rang(a) < rang(b); });
  zeigeKopf();
  zeigeKacheln();
  zeigeNebenUhr();
  // Eine neue Stoerung holt den Homebildschirm nach vorn
  if (detailDienst() && !offline() && (warStoerung || !uiStoerung())) zeigeDetail();
  else zeigeHome();
}

static void blaettern() {
  sekunden = 0;
  if (seiten < 2) return;
  seite = (seite + 1) % seiten;
  zeigeKacheln();
  zeigeNebenUhr();
}

void uiAntippen(int x, int y) {
  if (lv_screen_active() == seiteDetail) {
    sekunden = 0;
    if (y < KOPF + 8) return zeigeHome();  // die ganze Kopfzeile, der Knopf allein ist klein
    const Dienst *d = detailDienst();
    const int n = std::min<int>(MAX_BALKEN, d->verlauf.size());
    const int i = (x - DIA_X) / SCHRITT - (MAX_BALKEN - n);
    const bool balken = y >= DIA_Y - 8 && y < DIA_Y + DIA_H + 8 && i >= 0 && i < n;
    gewaehlt = balken ? d->verlauf[d->verlauf.size() - n + i].zeit : 0;
    return zeigeDetail();
  }
  if (lv_screen_active() != seiteLage) return;
  lv_obj_update_layout(seiteLage);  // sonst gelten die Positionen vom letzten Zeichnen
  for (const Kachel &k : kacheln) {
    lv_area_t a;
    lv_obj_get_coords(k.box, &a);
    if (lv_obj_has_flag(k.box, LV_OBJ_FLAG_HIDDEN) || x < a.x1 || x > a.x2 || y < a.y1 || y > a.y2) continue;
    if (offline()) return;  // ohne Verbindung waeren die Werte veraltet
    detailId = k.dienst->id;
    gewaehlt = 0;
    sekunden = 0;
    zeigeDetail();
    lv_screen_load(seiteDetail);
    return;
  }
  blaettern();
}

int uiGeoeffnet() { return detailId; }

bool uiStoerung() { return offline() || zaehle(AUS) > 0; }

void uiUhr(time_t t) {
  jetzt = t;
  char b[8] = "";
  struct tm l;
  localtime_r(&t, &l);
  if (t > 1700000000) strftime(b, sizeof b, "%H:%M", &l);
  if (strcmp(b, lv_label_get_text(uhr))) {
    lv_label_set_text(uhr, b);
    lv_label_set_text(dUhr, b);
  }
  zeigeNebenUhr();
  if (lv_screen_active() == seiteDetail) {
    if (++sekunden >= DETAIL_S) zeigeHome();  // im Rack soll nie eine Einzelansicht stehen bleiben
    return;
  }
  if (++sekunden < BLAETTERN_S) return;
  // Bei einer Stoerung bleibt Seite 1 stehen: dort stehen die gestoerten Dienste
  if (uiStoerung()) {
    sekunden = 0;
    if (seite) { seite = 0; zeigeKacheln(); zeigeNebenUhr(); }
  } else {
    blaettern();
  }
}
