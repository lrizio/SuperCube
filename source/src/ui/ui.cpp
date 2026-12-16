// SuperSpotCoreS3 touch UI for the 320x240 CoreS3 screen (about 41 x 31 mm). The SuperSpotX layout (480x272 scaled up, five tabs, pop-ups) has
// buttons that are far too small to hit here, so this is a different design: a HOME status screen and a MENU that leads to one small
// screen per job. A button is at least 56 px (7 mm) tall and at most three sit in a row; the whole header bar of every sub screen is
// a BACK button. Screens are built when opened and deleted when left (there are 18 of them; hidden widgets would cost internal RAM).
// Buttons never call the modem / Wi-Fi code directly (LVGL runs in its own task): they post a Command that the main loop executes.
#include "ui.h"
#include <lvgl.h>
#include <Preferences.h>
#include <ctype.h>
#include "config.h"
#include "../hw/display.h"
#include "../modem/mmdvm.h"
#include "../dstar/echo.h"
#include "../net/wifi_mgr.h"
#include "../dmr/dmr_net.h"
#include "../dmr/dmr_voice.h"
#include "../dmr/dmr_db.h"
#include "../dstar/dextra.h"
#include "../net/health.h"
#include "../presets.h"
#include "../screen.h"
#include "../hostdb.h"
#include "../profiles.h"
#include "../app.h"
#include "../calib.h"
#include "../common_refs.h"
#include "../calllog.h"
#include <time.h>
#include "glass.h"
#include "../ysf/ysf_net.h"
#include "../dv/dv_link.h"
#include "config.h"
#ifdef BOARD_WS2
#include "../power/power.h"
#endif
#include "logtee.h"            // LAST include: from here on Serial is the logging tee (browser log viewer)

namespace ui {

// ── palette ──
#define COL_TXT    lv_color_hex(0xE6EDF3)
#define COL_DIM    lv_color_hex(0x9AA7B6)
#define COL_OK     lv_color_hex(0x3DDC84)
#define COL_BAD    lv_color_hex(0xFF5252)
#define COL_WARN   lv_color_hex(0xFFB300)
#define COL_CYAN   lv_color_hex(0x28C8E6)
#define COL_YEL    lv_color_hex(0xFFE000)
#define COL_VAL    lv_color_hex(0xF4F8FF)

static const lv_font_t* FONT(int base) {
  switch (base) {
    case 14: return &lv_font_montserrat_14;
    case 16: return &lv_font_montserrat_16;
    case 20: return &lv_font_montserrat_20;
    default: return &lv_font_montserrat_28;
  }
}
static const int W = 320, H = 240, HDR = 34;         // screen size and the height of a sub screen's header (= back) bar

static QueueHandle_t cmdQ;
static void post(Cmd c, const char* a = "", const char* b = "") {
  Command m = {}; m.cmd = c; strlcpy(m.a, a, sizeof m.a); strlcpy(m.b, b, sizeof m.b);
  xQueueSend(cmdQ, &m, 0);
}
bool nextCommand(Command& c) { return xQueueReceive(cmdQ, &c, 0) == pdTRUE; }

// ── the "usual 3D look": glass buttons (glass.cpp), recessed dark wells, a blue gradient header with a cyan underline ──
enum Col : uint8_t { C_BLUE, C_GREEN, C_RED, C_YELLOW, C_PURPLE, C_ORANGE, NCOL };
static const uint32_t BASE[NCOL] = { 0x2D5596, 0x147A64, 0xD7231E, 0xF0CD19, 0x6A3FA0, 0xC8651B };
static lv_style_t stWell, stHeader, stGlass, stGlassPressed;

static void initStyles() {
  lv_style_init(&stGlass);
  lv_style_set_bg_opa(&stGlass, LV_OPA_TRANSP);
  lv_style_set_border_width(&stGlass, 0);
  lv_style_set_shadow_width(&stGlass, 0);
  lv_style_set_pad_all(&stGlass, 0);
  lv_style_init(&stGlassPressed);
  lv_style_set_translate_y(&stGlassPressed, 2);

  lv_style_init(&stWell);
  lv_style_set_radius(&stWell, 5);
  lv_style_set_bg_opa(&stWell, LV_OPA_COVER);
  lv_style_set_bg_color(&stWell, lv_color_hex(0x02040A));
  lv_style_set_border_width(&stWell, 2);
  lv_style_set_border_color(&stWell, lv_color_hex(0x2A364B));
  lv_style_set_pad_all(&stWell, 0);

  lv_style_init(&stHeader);
  lv_style_set_radius(&stHeader, 0);
  lv_style_set_bg_opa(&stHeader, LV_OPA_COVER);
  lv_style_set_bg_color(&stHeader, lv_color_hex(0x2F6FC8));
  lv_style_set_bg_grad_color(&stHeader, lv_color_hex(0x0C2A55));
  lv_style_set_bg_grad_dir(&stHeader, LV_GRAD_DIR_VER);
  lv_style_set_border_width(&stHeader, 2);
  lv_style_set_border_side(&stHeader, LV_BORDER_SIDE_BOTTOM);
  lv_style_set_border_color(&stHeader, COL_CYAN);
  lv_style_set_pad_all(&stHeader, 0);
}

// ── screens ──
enum Scr : int8_t { S_HOME, S_MENU, S_MORE, S_MODE, S_HEARD, S_LINK, S_RECENT, S_COMMON, S_OPTS, S_RADIO, S_PRESETS, S_MODEM,
                    S_WIFI, S_WIFIMORE, S_QR, S_PROFILES, S_PROFOPT, S_SCREEN, S_CAL, S_POWER, NSCR };
static lv_obj_t* cur = nullptr;                       // the screen on show (a full-size container)
static int curId = -1;
static int8_t hist[10]; static int hn = 0;            // where BACK goes
static void build(int id);
static void go(int id)   { if (curId >= 0 && curId != id && hn < 10) hist[hn++] = curId; build(id); }
static void goBack()     { const int id = hn > 0 ? hist[--hn] : S_HOME; build(id); }
static void goHome()     { hn = 0; build(S_HOME); }

// widgets of the screen on show (all null when their screen is not)
static lv_obj_t *lblWifi, *lblBat, *chipTx, *hBig, *hRssi, *hSub, *hModem, *hEcho;                     // HOME
static lv_obj_t *btnMode, *btnArm, *mLists;                                                    // MENU, MORE
static const int HD_N = 50;                                                                     // HEARD: calls listed (the browser has the full history)
static lv_obj_t *hdBox, *hdRow[HD_N], *hdAge[HD_N], *hdCall[HD_N], *hdInfo[HD_N], *hdNone;
static int hdMade = 0;                                                                          // rows created so far on this visit
static int8_t hdLinkMode[HD_N];                                                                 // what a tap on a row links (0 = nothing)
static char hdLinkVia[HD_N][24];
static lv_obj_t *lStatus, *lTarget, *btnRefLink;                                               // LINK
static lv_obj_t *rcList, *btnOptProto, *btnOptMod;                                             // RECENT, OPTIONS
static lv_obj_t *rFreq, *rMode, *rPwr;                                                         // RADIO
static lv_obj_t *prList;                                                                       // PRESETS
static lv_obj_t *mVer, *mStat, *mCfg, *mCount, *mBoot, *btnNet;                                // MODEM
static lv_obj_t *wStatus, *wList, *wmForget, *wmAp;                                            // WIFI, WIFI MORE
static lv_obj_t *qrTitle, *qrJoin, *qrOpen, *qrJoinCap, *qrOpenCap;                            // QR
static lv_obj_t *pfInfo, *pfList, *pfoName, *pfoAuto;                                          // PROFILES, PROFILE OPTIONS
static lv_obj_t *scVal, *scNightBtn, *scIdleBtn, *scAlertBtn;                                  // SCREEN
static lv_obj_t *kbPanel, *kbTitle, *kbTa, *kbKb, *kbShow;                                     // keyboard overlay
static lv_obj_t *calMsg, *calBig, *calBar, *calInfo, *calGoBtn;
#ifdef BOARD_WS2
static lv_obj_t *pwBig, *pwState, *pwBar, *pwArc[3], *pwVal[3], *pwUnit[3], *pwBasis, *pwCal, *pwSrcBtn, *pwCalBtn;          // POWER
#endif
static void clearPtrs() {
#ifdef BOARD_WS2
  pwBig = pwState = pwBar = pwBasis = pwCal = pwSrcBtn = pwCalBtn = nullptr;
#endif
  lblWifi = lblBat = chipTx = hBig = hRssi = hSub = hModem = hEcho = nullptr;
  btnMode = btnArm = mLists = nullptr;
  for (int i = 0; i < HD_N; i++) hdRow[i] = hdAge[i] = hdCall[i] = hdInfo[i] = nullptr;
  hdNone = lStatus = lTarget = btnRefLink = rcList = btnOptProto = btnOptMod = nullptr;
  rFreq = rMode = rPwr = prList = nullptr;
  calMsg = calBig = calBar = calInfo = calGoBtn = nullptr;
  mVer = mStat = mCfg = mCount = mBoot = btnNet = nullptr;
  wStatus = wList = wmForget = wmAp = nullptr;
  qrTitle = qrJoin = qrOpen = qrJoinCap = qrOpenCap = nullptr;
  pfInfo = pfList = pfoName = pfoAuto = nullptr;
  scVal = scNightBtn = scIdleBtn = scAlertBtn = nullptr;
}

static char bootText[96] = "";
void setBootInfo(const char* reason, uint32_t boots) {
  snprintf(bootText, sizeof bootText, "boot #%lu  last restart: %s", (unsigned long)boots, reason);
  displayLock(); if (mBoot) lv_label_set_text(mBoot, bootText); displayUnlock();
}
static char qrSig[200] = "";
static int prSel = -1; static char prSig[360] = "";   // prSel -1 = no preset picked
static int pfSel = 0; static char pfSig[400] = "";
static int kbMode = 0;                                // 0 Wi-Fi password, 1 reflector, 2 frequency, 3 preset name, 4 profile name, 5 D-STAR module letter
static char rowRef[8][48];
static int  nRef = 0;
static char refSig[160] = "";

static const int MAXROWS = 12;                        // Wi-Fi list cache (the callbacks must not touch wifimgr, which belongs to the main task)
static char rowSsid[MAXROWS][33];
static bool rowOpen[MAXROWS], rowSaved[MAXROWS];
static int  nRows = 0;
static char wSel[33] = "";
static char kbSsid[33] = "";
static char listSig[600] = "";

static void setText(lv_obj_t* l, const char* t) { if (l && strcmp(lv_label_get_text(l), t) != 0) lv_label_set_text(l, t); }
static lv_obj_t* mkLabel(lv_obj_t* p, const lv_font_t* f, lv_color_t c, int x, int y, int w) {
  lv_obj_t* l = lv_label_create(p);
  lv_obj_set_style_text_font(l, f, 0); lv_obj_set_style_text_color(l, c, 0);
  lv_obj_set_pos(l, x, y); if (w) lv_obj_set_width(l, w);
  lv_label_set_text(l, "");
  return l;
}
static lv_obj_t* mkWell(lv_obj_t* parent, int x, int y, int w, int h) {
  lv_obj_t* o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_add_style(o, &stWell, 0);
  lv_obj_set_pos(o, x, y); lv_obj_set_size(o, w, h);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
  return o;
}
// Glass button (glass.cpp paints the face). The colour lives in the object's user data. The text is plain white over a soft shadow:
// children 0 and 1 are the shadow copies, child 2 the text itself.
static void paintGlass(lv_layer_t* layer, const lv_area_t* a, Col col, bool pressed) {
  const int w = lv_area_get_width(a), h = lv_area_get_height(a);
  const lv_image_dsc_t* img = glass::face(w, h, BASE[col]);
  if (img) { lv_draw_image_dsc_t d; lv_draw_image_dsc_init(&d); d.src = img; lv_draw_image(layer, &d, a); }
  else { lv_draw_rect_dsc_t r; lv_draw_rect_dsc_init(&r); r.radius = glass::radius(w, h); r.bg_color = lv_color_hex(BASE[col]); lv_draw_rect(layer, &r, a); }
  if (pressed) { lv_draw_rect_dsc_t r; lv_draw_rect_dsc_init(&r); r.radius = glass::radius(w, h); r.bg_color = lv_color_black(); r.bg_opa = LV_OPA_40; lv_draw_rect(layer, &r, a); }
}
static void cbGlassDraw(lv_event_t* e) {
  lv_obj_t* b = (lv_obj_t*)lv_event_get_current_target(e);
  Col col = (Col)(intptr_t)lv_obj_get_user_data(b);
  lv_area_t a; lv_obj_get_coords(b, &a);
  paintGlass(lv_event_get_layer(e), &a, col, lv_obj_has_state(b, LV_STATE_PRESSED));
}
static lv_obj_t* mkBtn(lv_obj_t* parent, const char* text, int x, int y, int w, int h, lv_event_cb_t cb, intptr_t ud,
                       Col col = C_BLUE, const lv_font_t* font = nullptr) {
  if (!font) font = FONT(16);
  lv_obj_t* b = lv_button_create(parent);
  lv_obj_remove_style_all(b);
  lv_obj_add_style(b, &stGlass, 0);
  lv_obj_add_style(b, &stGlassPressed, LV_STATE_PRESSED);
  lv_obj_set_pos(b, x, y); lv_obj_set_size(b, w, h);
  lv_obj_set_user_data(b, (void*)(intptr_t)col);
  for (int i = 0; i < 3; i++) {
    lv_obj_t* l = lv_label_create(b);
    lv_label_set_text(l, text);
    lv_obj_set_width(l, w - 6);
    lv_label_set_long_mode(l, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(l, i == 2 ? lv_color_white() : lv_color_black(), 0);
    lv_obj_set_style_text_opa(l, i == 2 ? LV_OPA_COVER : i == 1 ? LV_OPA_70 : LV_OPA_TRANSP, 0);
    lv_obj_align(l, LV_ALIGN_CENTER, i == 1 ? 1 : 0, i == 1 ? 1 : 0);
  }
  lv_obj_add_event_cb(b, cbGlassDraw, LV_EVENT_DRAW_MAIN, nullptr);
  lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, (void*)ud);
  return b;
}
static void btnText(lv_obj_t* b, const char* t) {
  if (!b) return;
  for (int i = 0; i < 3; i++) { lv_obj_t* l = lv_obj_get_child(b, i); if (strcmp(lv_label_get_text(l), t) != 0) lv_label_set_text(l, t); }
}
static void btnColor(lv_obj_t* b, Col nw) {
  if (!b || (Col)(intptr_t)lv_obj_get_user_data(b) == nw) return;
  lv_obj_set_user_data(b, (void*)(intptr_t)nw); lv_obj_invalidate(b);
}
static void hiRow(lv_obj_t* r) {                         // the selected row of a list
  lv_color_t base = lv_color_hex(BASE[C_BLUE]);
  lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(r, lv_color_lighten(base, 70), 0);
  lv_obj_set_style_bg_grad_color(r, lv_color_darken(base, 40), 0); lv_obj_set_style_bg_grad_dir(r, LV_GRAD_DIR_VER, 0);
  lv_obj_set_style_text_color(r, lv_color_white(), 0);
}
static lv_obj_t* mkListRow(lv_obj_t* list, const char* text, lv_event_cb_t cb, intptr_t ud) {
  lv_obj_t* r = lv_list_add_button(list, nullptr, text);
  lv_obj_set_height(r, 46);
  lv_obj_set_style_text_font(r, FONT(16), 0);
  lv_obj_add_event_cb(r, cb, LV_EVENT_CLICKED, (void*)ud);
  return r;
}
static lv_obj_t* mkList(lv_obj_t* p, int x, int y, int w, int h) {
  lv_obj_t* l = lv_list_create(p);
  lv_obj_add_style(l, &stWell, 0);
  lv_obj_set_pos(l, x, y); lv_obj_set_size(l, w, h);
  return l;
}

// ── callbacks (LVGL task: only post commands / touch UI state) ──
static void cbBack(lv_event_t*)     { goBack(); }
static void cbGo(lv_event_t* e)     { go((int)(intptr_t)lv_event_get_user_data(e)); }
static void cbArm(lv_event_t*)      { post(Cmd::ARM_TOGGLE); }
static void cbReplay(lv_event_t*)   { post(Cmd::REPLAY); }
static void cbCfg(lv_event_t*)      { post(Cmd::MODEM_CONFIG); }
static void cbReset(lv_event_t*)    { post(Cmd::MODEM_RESET); }
static void cbNet(lv_event_t*)      { post(Cmd::NET_TOGGLE); }
static void cbScan(lv_event_t*)     { post(Cmd::WIFI_SCAN); }
static void cbAp(lv_event_t*)       { post(Cmd::WIFI_AP); }
static void cbQrClose(lv_event_t*)  { goBack(); }
static void cbHeardRow(lv_event_t* e) { const int i = (int)(intptr_t)lv_event_get_user_data(e); if (!hdLinkMode[i]) return; char a[40]; snprintf(a, sizeof a, "%d %s", hdLinkMode[i], hdLinkVia[i]); post(Cmd::HEARD_LINK, a); }
static void cbPrLists(lv_event_t*)  { post(Cmd::HOSTS_UPDATE); }
static void cbPrPlus(lv_event_t*)   { post(Cmd::POWER_DELTA, "10"); }
static void cbPrMinus(lv_event_t*)  { post(Cmd::POWER_DELTA, "-10"); }
static void cbScPlus(lv_event_t*)   { post(Cmd::SCREEN_DAY_DELTA, "10"); }
static void cbScMinus(lv_event_t*)  { post(Cmd::SCREEN_DAY_DELTA, "-10"); }
static void cbScNight(lv_event_t*)  { post(Cmd::SCREEN_NIGHT); }
static void cbScIdle(lv_event_t*)   { post(Cmd::SCREEN_IDLE); }
static void cbScAlert(lv_event_t*)  { post(Cmd::SCREEN_ALERT); }
static void cbForget(lv_event_t*)   { if (wSel[0]) post(Cmd::WIFI_FORGET, wSel); }
static void cbRefLink(lv_event_t*)  { post(Cmd::REF_LINK); }
static void cbRefProto(lv_event_t*) { post(Cmd::REF_PROTO); }
static void cbUniversal(lv_event_t*) { dmrnet::setUniversal(!dmrnet::universal()); }
static void cbPrRow(lv_event_t* e)  { prSel = (int)(intptr_t)lv_event_get_user_data(e); prSig[0] = 0; }
static void cbPrUse(lv_event_t*)    { if (prSel >= 0) { char a[8]; snprintf(a, sizeof a, "%d", prSel); post(Cmd::PRESET_USE, a); goHome(); } }
static void cbPrDel(lv_event_t*)    { if (prSel < 0) return; char a[8]; snprintf(a, sizeof a, "%d", prSel); post(Cmd::PRESET_DEL, a); prSel = -1; }
static void cbPfRow(lv_event_t* e)  { pfSel = (int)(intptr_t)lv_event_get_user_data(e); pfSig[0] = 0; }
static void cbPfUse(lv_event_t*)    { char a[8]; snprintf(a, sizeof a, "%d", pfSel); post(Cmd::PROFILE_USE, a); goHome(); }
static void cbPfDel(lv_event_t*)    { char a[8]; snprintf(a, sizeof a, "%d", pfSel); post(Cmd::PROFILE_DEL, a); pfSel = 0; pfSig[0] = 0; goBack(); }
static void cbPfAuto(lv_event_t*)   { char a[8]; snprintf(a, sizeof a, "%d", pfSel); post(Cmd::PROFILE_BIND, a); }
static void cbRow(lv_event_t* e) {                       // a Wi-Fi network row
  int i = (int)(intptr_t)lv_event_get_user_data(e);
  if (i < 0 || i >= nRows) return;
  strlcpy(wSel, rowSsid[i], sizeof wSel);
  listSig[0] = 0;
}
static void cbRefRow(lv_event_t* e) {
  int i = (int)(intptr_t)lv_event_get_user_data(e);
  if (i >= 0 && i < nRef) post(Cmd::REF_PICK, rowRef[i]);
  goBack();
}
static int modeNum(const mmdvm::RfConfig& c) {                  // 1 D-STAR, 2 YSF, 3 DMR, 4 P25, 5 NXDN, 6 M17
  return c.p25 ? 4 : c.nxdn ? 5 : c.m17 ? 6 : c.dmr ? 3 : (c.ysf && !c.dstar) ? 2 : 1;
}
static void cbMdPick(lv_event_t* e) {
  char a[4]; snprintf(a, sizeof a, "%d", (int)(intptr_t)lv_event_get_user_data(e)); post(Cmd::MODE_SET, a);
  goHome();
}
static void cbCmPick(lv_event_t* e) {                            // a common reflector / talkgroup: same command as a tap on a recent entry
  const int i = (int)(intptr_t)lv_event_get_user_data(e);
  int n = 0; const refs::Common* l = refs::list(modeNum(mmdvm::config()), n);
  if (i < n) post(Cmd::REF_PICK, l[i].code);
  goBack();
}

// ── keyboard overlay (built when opened, deleted when closed) ──
// â”€â”€ on-screen input: big keys â”€â”€
// One overlay (title, typed text and CANCEL stay on top) with three pads: a number keypad, a module-letter grid, and a two-step text picker
// (tap a group of letters, then the letter itself) for passwords and names. A pad is built the first time it is needed.
static lv_obj_t *kbNum, *kbTxt, *kbMod, *kbNumAbc;
static lv_obj_t *kbGrp[9], *kbCh[4], *kbBack, *kbShiftBtn, *kbPageBtn;
static lv_obj_t *kbModKey[12], *kbModTab[3];
static bool kbShift = false, kbSticky = false;                      // capitals: one letter only, or kept on (M17 names are capitals)
static int kbPage = 0, kbStep = 0, kbGroup = 0, kbModPage = 0;      // text pad: 0 letters / 1 symbols, 0 groups / 1 letters of a group
static const char* const LETTER_GROUPS[9] = { "abc", "def", "ghi", "jkl", "mno", "pqr", "stu", "vwx", "yz" };
static const char* const SYMBOL_GROUPS[9] = { ".-_ ", "@#$%", "&*+=", "!?,;", ":/\\|", "()[]", "{}<>", "'\"`~", "^" };

static void closeKb() {
  if (kbPanel) { lv_obj_delete_async(kbPanel); kbPanel = kbTitle = kbTa = kbKb = kbShow = nullptr; }
  kbNum = kbTxt = kbMod = kbNumAbc = nullptr;
}
static void kbCommit() {
  if (!kbTa) return;
  const char* t = lv_textarea_get_text(kbTa);
  if (kbMode == 4) post(Cmd::PROFILE_SAVE, t);
  else if (kbMode == 3) post(Cmd::PRESET_SAVE, t);
  else if (kbMode == 2) post(Cmd::SET_FREQ, t);
  else if (kbMode == 1) post(Cmd::REF_SELECT_TEXT, t);
  else post(Cmd::WIFI_CONNECT_NEW, kbSsid, t);
  closeKb();
}
static void cbShowPw(lv_event_t*) { if (kbTa) lv_textarea_set_password_mode(kbTa, !lv_textarea_get_password_mode(kbTa)); }
static void cbKbCancel(lv_event_t*) { closeKb(); }
static void kbType(char c) { if (kbTa) { char s[2] = { c, 0 }; lv_textarea_add_text(kbTa, s); } }
static void kbShowPad(int which);                                   // 0 numbers, 1 text, 2 module letters

// number keypad
static void cbNumKey(lv_event_t* e) { kbType((char)(intptr_t)lv_event_get_user_data(e)); }
static void cbDel(lv_event_t*)      { if (kbTa) lv_textarea_delete_char(kbTa); if (kbTxt) { kbStep = 0; } }
static void cbOk(lv_event_t*)       { kbCommit(); }
static void cbNumAbc(lv_event_t*)   { kbShowPad(1); }
static void kbBuildNum() {
  if (kbNum) return;
  kbNum = lv_obj_create(kbPanel);
  lv_obj_remove_style_all(kbNum); lv_obj_set_pos(kbNum, 0, 0); lv_obj_set_size(kbNum, W, H); lv_obj_remove_flag(kbNum, LV_OBJ_FLAG_SCROLLABLE); lv_obj_remove_flag(kbNum, LV_OBJ_FLAG_CLICKABLE);
  static const char KEYS[12] = { '1', '2', '3', '4', '5', '6', '7', '8', '9', 0, '0', '.' };
  for (int i = 0; i < 12; i++) {
    const int x = 4 + (i % 3) * 76, y = 64 + (i / 3) * 44;
    if (!KEYS[i]) { kbNumAbc = mkBtn(kbNum, "abc", x, y, 72, 40, cbNumAbc, 0, C_PURPLE, FONT(20)); continue; }
    char t[2] = { KEYS[i], 0 };
    mkBtn(kbNum, t, x, y, 72, 40, cbNumKey, KEYS[i], C_BLUE, FONT(28));
  }
  mkBtn(kbNum, "DEL", 232, 64, 84, 84, cbDel, 0, C_RED, FONT(20));
  mkBtn(kbNum, "OK", 232, 152, 84, 84, cbOk, 0, C_GREEN, FONT(28));
}

// module letters: three pages of twelve, a tap on a letter chooses it
static void kbModUpdate() {
  for (int i = 0; i < 12; i++) {
    const char c = 'A' + kbModPage * 12 + i;
    if (c > 'Z') { lv_obj_add_flag(kbModKey[i], LV_OBJ_FLAG_HIDDEN); continue; }
    lv_obj_remove_flag(kbModKey[i], LV_OBJ_FLAG_HIDDEN);
    char t[2] = { c, 0 }; btnText(kbModKey[i], t);
  }
  for (int i = 0; i < 3; i++) btnColor(kbModTab[i], i == kbModPage ? C_GREEN : C_BLUE);
}
static void cbModKey(lv_event_t* e) {
  const char c = (char)('A' + kbModPage * 12 + (int)(intptr_t)lv_event_get_user_data(e));
  char a[2] = { c, 0 }; post(Cmd::REF_MODULE, a); closeKb();
}
static void cbModTab(lv_event_t* e) { kbModPage = (int)(intptr_t)lv_event_get_user_data(e); kbModUpdate(); }
static void kbBuildMod() {
  if (kbMod) return;
  kbMod = lv_obj_create(kbPanel);
  lv_obj_remove_style_all(kbMod); lv_obj_set_pos(kbMod, 0, 0); lv_obj_set_size(kbMod, W, H); lv_obj_remove_flag(kbMod, LV_OBJ_FLAG_SCROLLABLE); lv_obj_remove_flag(kbMod, LV_OBJ_FLAG_CLICKABLE);
  for (int i = 0; i < 12; i++) kbModKey[i] = mkBtn(kbMod, "A", 4 + (i % 4) * 79, 64 + (i / 4) * 44, 75, 40, cbModKey, i, C_BLUE, FONT(28));
  static const char* const TABS[3] = { "A-L", "M-X", "Y-Z" };
  for (int i = 0; i < 3; i++) kbModTab[i] = mkBtn(kbMod, TABS[i], 4 + i * 105, 196, 101, 40, cbModTab, i, C_BLUE, FONT(20));
  kbModUpdate();
}

// text picker
static const char* kbGroupChars(int g) { return (kbPage ? SYMBOL_GROUPS : LETTER_GROUPS)[g]; }
static char kbCharCase(char c) { return (!kbPage && kbShift) ? (char)toupper((unsigned char)c) : c; }
static void kbTextUpdate() {
  if (!kbTxt) return;
  for (int g = 0; g < 9; g++) {
    if (kbStep) { lv_obj_add_flag(kbGrp[g], LV_OBJ_FLAG_HIDDEN); continue; }
    lv_obj_remove_flag(kbGrp[g], LV_OBJ_FLAG_HIDDEN);
    char lab[24]; int n = 0;
    for (const char* s = kbGroupChars(g); *s && n < 18; s++) {
      if (kbPage && n) lab[n++] = ' ';
      if (*s == ' ') { lab[n++] = 's'; lab[n++] = 'p'; lab[n++] = 'c'; } else lab[n++] = kbCharCase(*s);
    }
    lab[n] = 0; btnText(kbGrp[g], lab);
  }
  const char* s = kbGroupChars(kbGroup);
  for (int i = 0; i < 4; i++) {
    if (!kbStep || i >= (int)strlen(s)) { lv_obj_add_flag(kbCh[i], LV_OBJ_FLAG_HIDDEN); continue; }
    lv_obj_remove_flag(kbCh[i], LV_OBJ_FLAG_HIDDEN);
    char t[4] = { kbCharCase(s[i]), 0 }; if (s[i] == ' ') strcpy(t, "SPC");
    btnText(kbCh[i], t);
  }
  if (kbStep) lv_obj_remove_flag(kbBack, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(kbBack, LV_OBJ_FLAG_HIDDEN);
  btnColor(kbShiftBtn, kbShift ? C_GREEN : C_BLUE);
  btnText(kbPageBtn, kbPage ? "abc" : "#+=");
}
static void cbGrp(lv_event_t* e) { kbGroup = (int)(intptr_t)lv_event_get_user_data(e); kbStep = 1; kbTextUpdate(); }
static void cbCh(lv_event_t* e) {
  const char* s = kbGroupChars(kbGroup); const int i = (int)(intptr_t)lv_event_get_user_data(e);
  if (i < (int)strlen(s)) kbType(kbCharCase(s[i]));
  kbStep = 0; if (!kbSticky) kbShift = false;
  kbTextUpdate();
}
static void cbBackStep(lv_event_t*) { kbStep = 0; kbTextUpdate(); }
static void cbShift(lv_event_t*)    { kbShift = !kbShift; kbSticky = false; kbTextUpdate(); }
static void cbPageSw(lv_event_t*)   { kbPage ^= 1; kbStep = 0; kbTextUpdate(); }
static void cb123(lv_event_t*)      { kbShowPad(0); }
static void kbBuildText() {
  if (kbTxt) return;
  kbTxt = lv_obj_create(kbPanel);
  lv_obj_remove_style_all(kbTxt); lv_obj_set_pos(kbTxt, 0, 0); lv_obj_set_size(kbTxt, W, H); lv_obj_remove_flag(kbTxt, LV_OBJ_FLAG_SCROLLABLE); lv_obj_remove_flag(kbTxt, LV_OBJ_FLAG_CLICKABLE);
  for (int g = 0; g < 9; g++) kbGrp[g] = mkBtn(kbTxt, "abc", 4 + (g % 3) * 105, 64 + (g / 3) * 44, 101, 40, cbGrp, g, C_BLUE, FONT(20));
  for (int i = 0; i < 4; i++) kbCh[i] = mkBtn(kbTxt, "a", 4 + i * 79, 64, 75, 84, cbCh, i, C_BLUE, FONT(28));
  kbBack = mkBtn(kbTxt, "BACK", 4, 152, 312, 40, cbBackStep, 0, C_PURPLE, FONT(20));
  kbShiftBtn = mkBtn(kbTxt, "Aa", 4, 196, 50, 40, cbShift, 0, C_BLUE, FONT(20));
  kbPageBtn = mkBtn(kbTxt, "#+=", 58, 196, 50, 40, cbPageSw, 0, C_PURPLE, FONT(16));
  mkBtn(kbTxt, "123", 112, 196, 50, 40, cb123, 0, C_PURPLE, FONT(16));
  mkBtn(kbTxt, "DEL", 166, 196, 73, 40, cbDel, 0, C_RED, FONT(20));
  mkBtn(kbTxt, "OK", 243, 196, 73, 40, cbOk, 0, C_GREEN, FONT(20));
}
static void kbShowPad(int which) {
  if (which == 0) kbBuildNum(); else if (which == 1) kbBuildText(); else kbBuildMod();
  if (kbNum) { if (which == 0) lv_obj_remove_flag(kbNum, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(kbNum, LV_OBJ_FLAG_HIDDEN); }
  if (kbTxt) { if (which == 1) lv_obj_remove_flag(kbTxt, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(kbTxt, LV_OBJ_FLAG_HIDDEN); }
  if (kbMod) { if (which == 2) lv_obj_remove_flag(kbMod, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(kbMod, LV_OBJ_FLAG_HIDDEN); }
  if (which == 0 && kbNumAbc) { if (kbMode == 2) lv_obj_add_flag(kbNumAbc, LV_OBJ_FLAG_HIDDEN); else lv_obj_remove_flag(kbNumAbc, LV_OBJ_FLAG_HIDDEN); }   // a frequency is digits only
  if (which == 1) { kbStep = 0; kbTextUpdate(); }
}
static void openKb(int mode, const char* title, lv_keyboard_mode_t km, bool password) {
  if (kbPanel) return;
  kbMode = mode;
  kbPanel = lv_obj_create(lv_screen_active());
  lv_obj_remove_style_all(kbPanel);
  lv_obj_set_pos(kbPanel, 0, 0); lv_obj_set_size(kbPanel, W, H);
  lv_obj_set_style_bg_opa(kbPanel, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(kbPanel, lv_color_hex(0x03060D), 0);
  lv_obj_remove_flag(kbPanel, LV_OBJ_FLAG_SCROLLABLE);
  kbTitle = mkLabel(kbPanel, FONT(14), COL_CYAN, 6, 2, 308);
  lv_label_set_long_mode(kbTitle, LV_LABEL_LONG_CLIP);
  lv_label_set_text(kbTitle, title);
  kbTa = lv_textarea_create(kbPanel);
  lv_obj_set_pos(kbTa, 4, 22); lv_obj_set_size(kbTa, password ? 148 : 224, 38);
  lv_obj_add_style(kbTa, &stWell, 0);
  lv_obj_set_style_text_color(kbTa, COL_YEL, 0);
  lv_obj_set_style_text_font(kbTa, FONT(16), 0);
  lv_textarea_set_one_line(kbTa, true); lv_textarea_set_max_length(kbTa, 63); lv_textarea_set_password_mode(kbTa, password);
  if (password) kbShow = mkBtn(kbPanel, "show", 156, 22, 72, 38, cbShowPw, 0, C_BLUE, FONT(14));
  mkBtn(kbPanel, "CANCEL", 232, 22, 84, 38, cbKbCancel, 0, C_RED, FONT(14));       // always a way out
  kbShift = kbSticky = (km == LV_KEYBOARD_MODE_TEXT_UPPER); kbPage = 0; kbStep = 0; kbModPage = 0;
  if (mode == 5) { lv_obj_add_flag(kbTa, LV_OBJ_FLAG_HIDDEN); kbShowPad(2); }       // a module letter is one tap: no typed text
  else if (mode == 2 || (mode == 1 && km == LV_KEYBOARD_MODE_SPECIAL)) kbShowPad(0);
  else kbShowPad(1);
}
static void cbPrSave(lv_event_t*)  { openKb(3, "Name for this preset", LV_KEYBOARD_MODE_TEXT_LOWER, false); }
static void cbPfSave(lv_event_t*)  { openKb(4, "Name for this profile", LV_KEYBOARD_MODE_TEXT_LOWER, false); }
static void cbFreq(lv_event_t*)    { openKb(2, "Frequency in MHz (VHF or UHF), e.g. 145.500", LV_KEYBOARD_MODE_NUMBER, false); }
static void cbRefType(lv_event_t*) {
  const mmdvm::RfConfig& c = mmdvm::config();
  openKb(1, c.m17 ? "M17 reflector and module, e.g. VK7 C" : (c.p25 || c.nxdn) ? "Talkgroup, or TG@host:port" : c.dmr ? "Talkgroup number, e.g. 505" : "Reflector number, e.g. 757",
         c.m17 ? LV_KEYBOARD_MODE_TEXT_UPPER : LV_KEYBOARD_MODE_SPECIAL, false);   // digits first; "abc" switches to letters
}
static void cbRefModule(lv_event_t*) {
  const mmdvm::RfConfig& c = mmdvm::config();
  if (c.m17 || (c.ysf && !c.dstar && !c.dmr)) { post(Cmd::REF_MODULE); return; }      // YSF: the button still steps through the rooms
  openKb(5, "Module letter (A-Z)", LV_KEYBOARD_MODE_TEXT_UPPER, false);               // D-STAR: type the module letter
}
static void cbConnect(lv_event_t*) {
  if (!wSel[0]) return;
  int idx = -1;
  for (int i = 0; i < nRows; i++) if (strcmp(rowSsid[i], wSel) == 0) idx = i;
  if (idx >= 0 && rowSaved[idx]) { post(Cmd::WIFI_CONNECT_SAVED, wSel); return; }
  if (idx >= 0 && rowOpen[idx])  { post(Cmd::WIFI_CONNECT_NEW, wSel, ""); return; }
  strlcpy(kbSsid, wSel, sizeof kbSsid);                          // secured, not saved: ask for the password
  char t[64]; snprintf(t, sizeof t, "Password for %.40s", kbSsid);
  openKb(0, t, LV_KEYBOARD_MODE_TEXT_LOWER, true);
}

// ── screen builders ──
// The header of every sub screen: a bar across the top; tapping anywhere on it goes BACK.
static void mkHeader(lv_obj_t* p, const char* title) {
  lv_obj_t* bar = lv_obj_create(p);
  lv_obj_remove_style_all(bar);
  lv_obj_add_style(bar, &stHeader, 0);
  lv_obj_set_pos(bar, 0, 0); lv_obj_set_size(bar, W, HDR);
  lv_obj_remove_flag(bar, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(bar, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(bar, cbBack, LV_EVENT_CLICKED, nullptr);
  char t[48]; snprintf(t, sizeof t, LV_SYMBOL_LEFT "  %s", title);
  lv_obj_t* l = mkLabel(bar, FONT(20), lv_color_white(), 10, 5, 296);
  lv_label_set_long_mode(l, LV_LABEL_LONG_CLIP);
  lv_label_set_text(l, t);
}
static lv_obj_t* tile(lv_obj_t* p, const char* text, int i, int rowH, lv_event_cb_t cb, intptr_t ud, Col col, const lv_font_t* f = nullptr) {
  return mkBtn(p, text, 4 + (i % 2) * 162, 38 + (i / 2) * (rowH + 6), 150, rowH, cb, ud, col, f ? f : FONT(20));
}
// "-"  value  "+" : a stepper row
static lv_obj_t* stepper(lv_obj_t* p, int y, int h, lv_event_cb_t minus, lv_event_cb_t plus) {
  mkBtn(p, "-", 4, y, 96, h, minus, 0, C_BLUE, FONT(28));
  mkBtn(p, "+", 220, y, 96, h, plus, 0, C_BLUE, FONT(28));
  lv_obj_t* v = mkLabel(p, FONT(28), COL_VAL, 104, y + (h - 34) / 2, 112);
  lv_obj_set_style_text_align(v, LV_TEXT_ALIGN_CENTER, 0);
  return v;
}

// Screen lock: a long press anywhere on the home page locks the screen, another long press anywhere unlocks it. While locked a see-through
// layer above everything swallows all touches; the home page stays live underneath. Saved: a restart comes back locked.
static const uint32_t LOCK_HOLD_MS = 1500;
static lv_obj_t *lockLayer, *holdProg;
static uint32_t holdStartMs = 0;
static bool holdDone = false;
static void cbHold(lv_event_t* e);
static void saveLock(bool on) { Preferences p; if (p.begin("uilock", false)) { if (p.getBool("on", false) != on) p.putBool("on", on); p.end(); } }
static bool savedLock() { Preferences p; bool on = false; if (p.begin("uilock", false)) { on = p.getBool("on", false); p.end(); } return on; }
static void setLocked(bool on) {
  if (on == (lockLayer != nullptr)) return;
  saveLock(on);
  if (!on) { lv_obj_delete_async(lockLayer); lockLayer = nullptr; Serial.println("[ui] screen unlocked"); return; }
  lockLayer = lv_obj_create(lv_screen_active());          // on the screen itself, so screenshots show it
  lv_obj_remove_style_all(lockLayer);
  lv_obj_set_pos(lockLayer, 0, 0); lv_obj_set_size(lockLayer, W, H);
  lv_obj_add_flag(lockLayer, LV_OBJ_FLAG_CLICKABLE); lv_obj_remove_flag(lockLayer, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_event_cb(lockLayer, cbHold, LV_EVENT_ALL, nullptr);
  lv_obj_t* bar = mkWell(lockLayer, 0, 160, W, H - 160);     // in place of the home buttons: says that the screen is locked
  lv_obj_set_style_bg_color(bar, lv_color_hex(0x0A1428), 0); lv_obj_set_style_bg_grad_dir(bar, LV_GRAD_DIR_NONE, 0); lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
  lv_obj_remove_flag(bar, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_t* t = mkLabel(bar, FONT(20), COL_WARN, 0, 16, W - 4); lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0); lv_label_set_text(t, "SCREEN LOCKED");
  t = mkLabel(bar, FONT(14), COL_DIM, 0, 46, W - 4); lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0); lv_label_set_text(t, "long press to unlock");
  Serial.println("[ui] screen locked");
}
static void cbHold(lv_event_t* e) {
  const lv_event_code_t code = lv_event_get_code(e);
  if (code == LV_EVENT_PRESSED) { holdStartMs = millis(); holdDone = false; }
  else if (code == LV_EVENT_PRESSING && !holdDone) {
    const uint32_t held = millis() - holdStartMs;
    if (held >= LOCK_HOLD_MS) {
      holdDone = true;
      lv_indev_wait_release(lv_indev_active());          // lifting the finger must not also count as a tap
      lv_obj_add_flag(holdProg, LV_OBJ_FLAG_HIDDEN);
      setLocked(!lockLayer);
    } else if (held > 350) {                             // not for an ordinary tap: a line grows along the bottom while held
      lv_obj_remove_flag(holdProg, LV_OBJ_FLAG_HIDDEN); lv_obj_move_foreground(holdProg);
      lv_obj_set_width(holdProg, W * held / LOCK_HOLD_MS);
    }
  } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) lv_obj_add_flag(holdProg, LV_OBJ_FLAG_HIDDEN);
}
static void holdWatch(lv_obj_t* o) {                         // every touchable part of the home page
  if (lv_obj_has_flag(o, LV_OBJ_FLAG_CLICKABLE)) lv_obj_add_event_cb(o, cbHold, LV_EVENT_ALL, nullptr);
  for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) holdWatch(lv_obj_get_child(o, i));
}
static void buildHome(lv_obj_t* p) {
  lv_obj_t* bar = lv_obj_create(p);
  lv_obj_remove_style_all(bar);
  lv_obj_add_style(bar, &stHeader, 0);
  lv_obj_set_pos(bar, 0, 0); lv_obj_set_size(bar, W, 34);
  lv_obj_remove_flag(bar, LV_OBJ_FLAG_SCROLLABLE);
  lblWifi = mkLabel(bar, FONT(14), COL_WARN, 8, 8, 156);
  lv_label_set_long_mode(lblWifi, LV_LABEL_LONG_CLIP);
  lblBat = mkLabel(bar, FONT(14), COL_TXT, 122, 8, 44); lv_obj_set_style_text_align(lblBat, LV_TEXT_ALIGN_RIGHT, 0);
  lv_label_set_text(lblBat, "");
  chipTx = mkBtn(bar, "RX only", 170, 3, 146, 28, cbArm, 0, C_BLUE, FONT(14));       // the TX state; a tap arms / disarms
  lv_obj_t* well = mkWell(p, 4, 38, 312, 120);
  hBig   = mkLabel(well, FONT(28), COL_TXT, 8, 4, 206);
  hRssi  = mkLabel(well, FONT(14), COL_OK, 216, 12, 88); lv_obj_set_style_text_align(hRssi, LV_TEXT_ALIGN_RIGHT, 0);
  hSub   = mkLabel(well, FONT(14), COL_VAL, 8, 44, 296);
  hModem = mkLabel(well, FONT(14), COL_VAL, 8, 66, 296);
  hEcho  = mkLabel(well, FONT(14), COL_DIM, 8, 88, 296);
  lv_label_set_long_mode(hBig, LV_LABEL_LONG_CLIP);
  lv_label_set_long_mode(hSub, LV_LABEL_LONG_CLIP); lv_label_set_long_mode(hModem, LV_LABEL_LONG_CLIP);
  lv_label_set_long_mode(hEcho, LV_LABEL_LONG_SCROLL_CIRCULAR);          // a long message scrolls along its own line
  mkBtn(p, "HEARD", 4, 164, 100, 70, cbGo, S_HEARD, C_BLUE, FONT(16));
  mkBtn(p, "LINK", 110, 164, 100, 70, cbGo, S_LINK, C_GREEN, FONT(16));
  mkBtn(p, "MENU", 216, 164, 100, 70, cbGo, S_MENU, C_PURPLE, FONT(16));
  if (!holdProg) {
    holdProg = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(holdProg);
    lv_obj_set_pos(holdProg, 0, H - 6); lv_obj_set_size(holdProg, 0, 6);
    lv_obj_set_style_bg_color(holdProg, COL_CYAN, 0); lv_obj_set_style_bg_opa(holdProg, LV_OPA_COVER, 0);
    lv_obj_remove_flag(holdProg, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(holdProg, LV_OBJ_FLAG_HIDDEN);
  }
  holdWatch(p);
}
static void buildMenu(lv_obj_t* p) {
  mkHeader(p, "MENU");
  btnMode = tile(p, "MODE", 0, 62, cbGo, S_MODE, C_GREEN, FONT(16));
  tile(p, "LINK", 1, 62, cbGo, S_LINK, C_GREEN);
  tile(p, "HEARD", 2, 62, cbGo, S_HEARD, C_BLUE);
  tile(p, "RADIO", 3, 62, cbGo, S_RADIO, C_ORANGE);
  tile(p, "WI-FI", 4, 62, cbGo, S_WIFI, C_BLUE);
  tile(p, "MORE", 5, 62, cbGo, S_MORE, C_PURPLE);
}
static void buildMore(lv_obj_t* p) {
  mkHeader(p, "MORE");
  tile(p, "MODEM", 0, 56, cbGo, S_MODEM, C_BLUE);
  tile(p, "PROFILES", 1, 56, cbGo, S_PROFILES, C_PURPLE);
  tile(p, "SCREEN", 2, 56, cbGo, S_SCREEN, C_BLUE);
  btnArm = tile(p, "ARM TX", 3, 56, cbArm, 0, C_BLUE);
  tile(p, "UPDATE LISTS", 4, 56, cbPrLists, 0, C_ORANGE, FONT(16));
#ifdef BOARD_WS2
  tile(p, "POWER", 5, 56, cbGo, S_POWER, C_GREEN);         // QR CODES is still under WI-FI > MORE
#else
  tile(p, "QR CODES", 5, 56, cbGo, S_QR, C_PURPLE);
#endif
  mLists = mkLabel(p, FONT(14), COL_CYAN, 6, 222, 308);
  lv_label_set_long_mode(mLists, LV_LABEL_LONG_CLIP);
}
static void buildMode(lv_obj_t* p) {
  mkHeader(p, "SELECT MODE");
  static const char* const MD[6] = { "D-STAR", "YSF", "DMR", "P25", "NXDN", "M17" };
  static const Col MC[6] = { C_GREEN, C_PURPLE, C_ORANGE, C_RED, C_BLUE, C_YELLOW };   // the colours of the mode on the MENU tile
  const int now = modeNum(mmdvm::config());
  for (int i = 0; i < 6; i++) {
    lv_obj_t* b = tile(p, MD[i], i, 62, cbMdPick, i + 1, MC[i]);
    if (i + 1 == now) { lv_obj_set_style_outline_color(b, COL_YEL, 0); lv_obj_set_style_outline_pad(b, 1, 0); lv_obj_set_style_outline_width(b, 3, 0); }   // yellow ring: the mode in use
  }
}
static void buildHeard(lv_obj_t* p) {
  mkHeader(p, "HEARD");
  lv_obj_t* box = lv_obj_create(p);                                  // scrolls up and down with a finger
  lv_obj_remove_style_all(box);
  lv_obj_set_pos(box, 0, HDR + 2); lv_obj_set_size(box, W, H - HDR - 2);
  lv_obj_set_scroll_dir(box, LV_DIR_VER);
  lv_obj_set_style_pad_all(box, 4, 0);
  lv_obj_set_style_width(box, 6, LV_PART_SCROLLBAR);                 // a bright scroll bar, so it is clear there is more
  lv_obj_set_style_bg_color(box, COL_CYAN, LV_PART_SCROLLBAR);
  lv_obj_set_style_bg_opa(box, LV_OPA_COVER, LV_PART_SCROLLBAR);
  lv_obj_set_style_radius(box, 3, LV_PART_SCROLLBAR);
  lv_obj_set_style_pad_right(box, 3, LV_PART_SCROLLBAR);
  hdBox = box; hdMade = 0;
  hdNone = mkLabel(box, FONT(20), COL_DIM, 8, 40, 290);
}
static void heardMakeRow(int i) {                                    // rows are created as the list grows
  lv_obj_t* r = mkWell(hdBox, 0, i * 62, 304, 58);                   // a swipe on a row scrolls the box; a tap on a reflector call links it
  lv_obj_add_flag(r, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(r, cbHeardRow, LV_EVENT_CLICKED, (void*)(intptr_t)i);
  hdRow[i]  = r;
  hdCall[i] = mkLabel(r, FONT(20), COL_YEL, 8, 4, 170);
  hdAge[i]  = mkLabel(r, FONT(14), COL_DIM, 180, 8, 116); lv_obj_set_style_text_align(hdAge[i], LV_TEXT_ALIGN_RIGHT, 0);
  hdInfo[i] = mkLabel(r, FONT(14), COL_VAL, 8, 32, 288);
  lv_label_set_long_mode(hdCall[i], LV_LABEL_LONG_CLIP); lv_label_set_long_mode(hdInfo[i], LV_LABEL_LONG_CLIP); lv_label_set_long_mode(hdAge[i], LV_LABEL_LONG_CLIP);
}
static void buildLink(lv_obj_t* p) {
  mkHeader(p, "LINK");
  lStatus = mkLabel(p, FONT(14), COL_CYAN, 6, 38, 308);
  lv_label_set_long_mode(lStatus, LV_LABEL_LONG_SCROLL_CIRCULAR);
  lTarget = mkLabel(p, FONT(28), COL_YEL, 6, 56, 308);
  lv_label_set_long_mode(lTarget, LV_LABEL_LONG_CLIP);
  btnRefLink = mkBtn(p, "LINK", 4, 96, 150, 60, cbRefLink, 0, C_GREEN, FONT(20));
  mkBtn(p, "TYPE", 166, 96, 150, 60, cbRefType, 0, C_BLUE, FONT(20));
  mkBtn(p, "RECENT", 4, 164, 100, 70, cbGo, S_RECENT, C_BLUE, FONT(16));
  mkBtn(p, "COMMON", 110, 164, 100, 70, cbGo, S_COMMON, C_BLUE, FONT(16));
  mkBtn(p, "OPTIONS", 216, 164, 100, 70, cbGo, S_OPTS, C_PURPLE, FONT(16));
}
static void buildRecent(lv_obj_t* p) {
  mkHeader(p, "RECENT");
  rcList = mkList(p, 0, HDR + 2, W, H - HDR - 2);
}
static void buildCommon(lv_obj_t* p) {
  const int m = modeNum(mmdvm::config());
  static const char* const MN[] = { "", "D-STAR", "YSF", "DMR", "P25", "NXDN", "M17" };
  char t[48]; snprintf(t, sizeof t, "COMMON %s", (m >= 3 && m <= 5) ? "TALKGROUPS" : "REFLECTORS"); (void)MN;
  mkHeader(p, t);
  lv_obj_t* l = mkList(p, 0, HDR + 2, W, H - HDR - 2);
  int n = 0; const refs::Common* list = refs::list(m, n);
  for (int i = 0; i < n && i < 12; i++) mkListRow(l, list[i].label, cbCmPick, i);
}
static void buildOpts(lv_obj_t* p) {
  mkHeader(p, "LINK OPTIONS");
  const mmdvm::RfConfig& c = mmdvm::config();
  if (c.p25 || c.nxdn) { lv_label_set_text(mkLabel(p, FONT(16), COL_DIM, 10, 50, 300), "No options for this mode."); return; }
  if (c.dmr) { btnOptProto = mkBtn(p, "DEFAULT TALKGROUPS", 4, 44, 312, 70, cbRefProto, 0, C_ORANGE, FONT(16)); btnOptMod = mkBtn(p, "UNIVERSAL", 4, 124, 312, 70, cbUniversal, 0, C_PURPLE, FONT(16)); return; }
  if (c.m17) { btnOptMod = mkBtn(p, "MODULE", 4, 44, 312, 70, cbRefModule, 0, C_PURPLE, FONT(20)); return; }
  btnOptProto = mkBtn(p, "PROTO", 4, 44, 312, 70, cbRefProto, 0, C_ORANGE, FONT(20));
  btnOptMod   = mkBtn(p, "MODULE", 4, 124, 312, 70, cbRefModule, 0, C_PURPLE, FONT(20));
}
static void buildRadio(lv_obj_t* p) {
  mkHeader(p, "RADIO");
  rFreq = mkLabel(p, FONT(28), COL_YEL, 8, 40, 304);
  rMode = mkLabel(p, FONT(14), COL_DIM, 8, 76, 304);
  lv_label_set_long_mode(rFreq, LV_LABEL_LONG_CLIP); lv_label_set_long_mode(rMode, LV_LABEL_LONG_CLIP);
  rPwr = stepper(p, 100, 60, cbPrMinus, cbPrPlus);
  mkBtn(p, "TYPE FREQ", 4, 168, 100, 64, cbFreq, 0, C_PURPLE, FONT(14));
  mkBtn(p, "PRESETS", 110, 168, 100, 64, cbGo, S_PRESETS, C_BLUE, FONT(14));
  mkBtn(p, "CALIBRATE", 216, 168, 100, 64, cbGo, S_CAL, C_ORANGE, FONT(14));
}
// CALIBRATE: find the receive offset with the radio transmitting (calib.cpp does the work)
static void cbCalGo(lv_event_t*) { if (calib::state() == calib::State::DONE) calib::requestSave(); else if (!calib::active()) calib::requestStart(); }
static void cbCalStop(lv_event_t*) { calib::requestCancel(); }
static void buildCal(lv_obj_t* p) {
  mkHeader(p, "CALIBRATE");
  calMsg = mkLabel(p, FONT(16), COL_TXT, 8, 40, 304);
  lv_label_set_long_mode(calMsg, LV_LABEL_LONG_WRAP);
  calBig = mkLabel(p, FONT(28), COL_YEL, 8, 96, 304);
  lv_obj_t* track = mkWell(p, 8, 134, 304, 14);
  calBar = lv_obj_create(track); lv_obj_remove_style_all(calBar);
  lv_obj_set_pos(calBar, 0, 0); lv_obj_set_size(calBar, 0, 14);
  lv_obj_set_style_bg_color(calBar, COL_CYAN, 0); lv_obj_set_style_bg_opa(calBar, LV_OPA_COVER, 0);
  calInfo = mkLabel(p, FONT(14), COL_CYAN, 8, 154, 304);
  calGoBtn = mkBtn(p, "START", 4, 178, 150, 58, cbCalGo, 0, C_GREEN, FONT(20));
  mkBtn(p, "CANCEL", 166, 178, 150, 58, cbCalStop, 0, C_RED, FONT(20));
}
static void buildPresets(lv_obj_t* p) {
  mkHeader(p, "PRESETS");
  prList = mkList(p, 0, HDR + 2, W, 130);
  mkBtn(p, "USE", 4, 172, 100, 60, cbPrUse, 0, C_GREEN, FONT(16));
  mkBtn(p, "SAVE", 110, 172, 100, 60, cbPrSave, 0, C_BLUE, FONT(16));
  mkBtn(p, "DELETE", 216, 172, 100, 60, cbPrDel, 0, C_RED, FONT(16));
  prSel = -1; prSig[0] = 0;
}
#ifdef BOARD_WS2
static void cbPwSrc(lv_event_t*) { power::requestNextForce(); }
// A tap starts a calibration run. Cancelling takes a long press: one stray or ghost touch must not throw away hours of a run.
static void cbPwCal(lv_event_t*) { if (power::calState() == power::Cal::OFF) power::requestCal(); }
static void cbPwCalHold(lv_event_t* e) {
  static uint32_t startMs = 0;
  static bool armed = false;                                  // pressed while there was a run to cancel
  const lv_event_code_t code = lv_event_get_code(e);
  if (code == LV_EVENT_PRESSED) { startMs = millis(); armed = power::calState() != power::Cal::OFF; }
  else if (code == LV_EVENT_PRESSING && armed && millis() - startMs >= LOCK_HOLD_MS) {
    armed = false;
    lv_indev_wait_release(lv_indev_active());                 // lifting the finger must not start a new run
    power::requestCal();
  }
}
// A 270 degree dial with the value in the middle and the unit under it. 88 px across.
static void mkGauge(lv_obj_t* p, int i, int x, int y, int lo, int hi) {
  lv_obj_t* a = lv_arc_create(p);
  lv_obj_set_pos(a, x, y); lv_obj_set_size(a, 88, 88);
  lv_arc_set_bg_angles(a, 135, 45);
  lv_arc_set_range(a, lo, hi); lv_arc_set_value(a, lo);
  lv_obj_remove_flag(a, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_pad_all(a, 0, LV_PART_MAIN);
  lv_obj_set_style_opa(a, LV_OPA_TRANSP, LV_PART_KNOB);
  lv_obj_set_style_arc_width(a, 9, LV_PART_MAIN); lv_obj_set_style_arc_width(a, 9, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(a, lv_color_hex(0x1C2C44), LV_PART_MAIN);
  pwArc[i] = a;
  pwVal[i]  = mkLabel(p, FONT(18), COL_TXT, x, y + 31, 88);
  pwUnit[i] = mkLabel(p, FONT(14), COL_DIM, x, y + 55, 88);
  lv_obj_set_style_text_align(pwVal[i], LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_align(pwUnit[i], LV_TEXT_ALIGN_CENTER, 0);
}
static void setGauge(int i, int v, uint32_t color, const char* val, const char* unit) {
  lv_arc_set_value(pwArc[i], v);                              // LVGL clamps it to the dial's range
  lv_obj_set_style_arc_color(pwArc[i], lv_color_hex(color), LV_PART_INDICATOR);
  setText(pwVal[i], val); setText(pwUnit[i], unit);
}
static void buildPower(lv_obj_t* p) {
  mkHeader(p, "POWER");
  pwBig   = mkLabel(p, FONT(28), COL_YEL, 8, 40, 120);
  pwState = mkLabel(p, FONT(14), COL_TXT, 130, 40, 184);
  lv_label_set_long_mode(pwState, LV_LABEL_LONG_WRAP);
  lv_obj_t* track = mkWell(p, 8, 76, 304, 10);
  pwBar = lv_obj_create(track); lv_obj_remove_style_all(pwBar);
  lv_obj_set_pos(pwBar, 0, 0); lv_obj_set_size(pwBar, 0, 10);
  lv_obj_set_style_bg_opa(pwBar, LV_OPA_COVER, 0);
  mkGauge(p, 0, 9, 91, 3000, 4300);                           // volts (mV)
  mkGauge(p, 1, 116, 91, 0, 1000);                            // mA, either direction
  mkGauge(p, 2, 223, 91, 0, 4000);                            // W (mW)
  pwBasis = mkLabel(p, FONT(14), COL_DIM, 8, 169, 304);
  pwCal   = mkLabel(p, FONT(14), COL_CYAN, 8, 169, 304);      // takes the basis line's place while there is something to say
  pwSrcBtn = mkBtn(p, "SOURCE: AUTO", 4, 191, 154, 45, cbPwSrc, 0, C_BLUE, FONT(14));
  pwCalBtn = mkBtn(p, "CALIBRATE", 162, 191, 154, 45, cbPwCal, 0, C_ORANGE, FONT(14));
  lv_obj_add_event_cb(pwCalBtn, cbPwCalHold, LV_EVENT_ALL, nullptr);
}
static void updatePower(char* b, size_t bn) {
  const power::Estimator& e = power::est();
  const bool usb = e.source() == power::Src::USB;
  const int early = e.early(), pct = early >= 0 ? early : e.pct();          // early: a rough figure while the battery settles
  const int chg = e.chargePct(), shown = chg >= 0 ? chg : pct;              // with a sensor: the counted charge, on USB too
  if (chg >= 0) snprintf(b, bn, "%s%d%%", e.synced() ? "" : "~", chg); else if (usb) snprintf(b, bn, "USB"); else if (pct < 0) snprintf(b, bn, "--"); else snprintf(b, bn, "%s%d%%", early >= 0 ? "~" : "", pct);
  setText(pwBig, b);
  if (usb && e.currentOk() && e.ma() < -20) snprintf(b, bn, "On USB.%cCharging at %.0f mA", 10, -e.ma());
  else if (usb && e.full()) snprintf(b, bn, "On USB.%cFully charged.", 10);
  else if (usb && e.hasMeter()) snprintf(b, bn, "On USB. Not charging%c(full, or switch off).", 10);
  else if (usb) snprintf(b, bn, "On USB.%cCharges if switch is on.", 10);
  else if (pct < 0) snprintf(b, bn, "On battery. Reading it in %d s", e.settleS());
  else if (early >= 0) snprintf(b, bn, "About %d h %02d m left%cSettling, %d s to go", e.earlyMinutes() / 60, e.earlyMinutes() % 60, 10, e.settleS());
  else snprintf(b, bn, "On battery for %lu h %02lu m%cAbout %d h %02d m left", (unsigned long)(e.onBatteryS() / 3600), (unsigned long)(e.onBatteryS() / 60 % 60), 10, e.minutesLeft() / 60, e.minutesLeft() % 60);
  setText(pwState, b);
  lv_obj_set_width(pwBar, shown < 0 ? 0 : 304 * shown / 100);
  lv_obj_set_style_bg_color(pwBar, shown <= 15 ? lv_color_hex(0xFF7A74) : shown <= 30 ? lv_color_hex(0xFFB300) : lv_color_hex(0x4ADE80), 0);
  {                                                           // green = charging, amber = drawn from the battery
    const float ma = e.ma(), w = e.mv() * ma / 1e6f;
    const uint32_t flow = ma < 0 ? 0x4ADE80 : 0xFFB300;
    snprintf(b, bn, "%.2f", e.mv() / 1000.0);
    setGauge(0, e.mv(), e.mv() < 3500 ? 0xFF7A74 : e.mv() < 3700 ? 0xFFB300 : 0x38BDF8, b, "V");
    if (e.currentOk()) {
      snprintf(b, bn, "%.0f", ma); setGauge(1, (int)fabsf(ma), flow, b, "mA");
      snprintf(b, bn, "%.2f", w);  setGauge(2, (int)(fabsf(w) * 1000), flow, b, "W");
    } else { setGauge(1, 0, flow, "--", "mA"); setGauge(2, 0, flow, "--", "W"); }
  }
  if (e.counted()) snprintf(b, bn, "%.0f of %.0f mAh. %s", e.chargeMah(), e.capacityMah(), e.calibrated ? "Calibrated" : "Not calibrated");
  else if (e.hasMeter()) snprintf(b, bn, "INA219. %s %.0f mAh", e.calibrated ? "Calibrated:" : "Not calibrated:", e.capacityMah());
  else if (e.calibrated) snprintf(b, bn, "Calibrated: %d h %02d m from full", (int)e.runtimeMin / 60, (int)e.runtimeMin % 60);
  else snprintf(b, bn, "Not calibrated (using 230 mA)");
  setText(pwBasis, b);
  const power::Cal cs = power::calState();
  if (cs == power::Cal::ARMED) snprintf(b, bn, "Waiting: unplug a fully charged unit.");
  else if (cs == power::Cal::RUNNING) snprintf(b, bn, "Calibrating: %d h %02d m so far", power::calMinutes() / 60, power::calMinutes() % 60);
  else if (power::calNote()[0]) snprintf(b, bn, "Calibration %s", power::calNote());
  else b[0] = 0;
  setText(pwCal, b);
  if (b[0]) lv_obj_add_flag(pwBasis, LV_OBJ_FLAG_HIDDEN); else lv_obj_remove_flag(pwBasis, LV_OBJ_FLAG_HIDDEN);
  btnText(pwSrcBtn, e.force() == power::Force::AUTO ? "SOURCE: AUTO" : e.force() == power::Force::USB ? "SOURCE: USB" : "SOURCE: BATTERY");
  btnText(pwCalBtn, cs == power::Cal::OFF ? "CALIBRATE" : "HOLD TO CANCEL");
}
#endif
static void buildModem(lv_obj_t* p) {
  mkHeader(p, "MODEM");
  mVer   = mkLabel(p, FONT(14), COL_DIM, 6, 38, 308);
  mStat  = mkLabel(p, FONT(14), COL_VAL, 6, 56, 308);
  mCfg   = mkLabel(p, FONT(14), COL_VAL, 6, 74, 308);
  mCount = mkLabel(p, FONT(14), COL_VAL, 6, 92, 308);
  mBoot  = mkLabel(p, FONT(14), COL_DIM, 6, 110, 308);
  lv_obj_t* ls[5] = { mVer, mStat, mCfg, mCount, mBoot };
  for (lv_obj_t* l : ls) lv_label_set_long_mode(l, LV_LABEL_LONG_CLIP);
  lv_label_set_text(mBoot, bootText);
  mkBtn(p, "CONFIG", 4, 130, 150, 50, cbCfg, 0, C_BLUE, FONT(16));
  mkBtn(p, "RESET", 166, 130, 150, 50, cbReset, 0, C_RED, FONT(16));
  mkBtn(p, "REPLAY", 4, 184, 150, 50, cbReplay, 0, C_BLUE, FONT(16));
  btnNet = mkBtn(p, "NET", 166, 184, 150, 50, cbNet, 0, C_BLUE, FONT(16));
}
static void buildWifi(lv_obj_t* p) {
  mkHeader(p, "WI-FI");
  wStatus = mkLabel(p, FONT(14), COL_CYAN, 6, 38, 308);
  lv_label_set_long_mode(wStatus, LV_LABEL_LONG_CLIP);
  wList = mkList(p, 4, 56, 312, 106);
  mkBtn(p, "SCAN", 4, 168, 100, 66, cbScan, 0, C_BLUE, FONT(16));
  mkBtn(p, "CONNECT", 110, 168, 100, 66, cbConnect, 0, C_GREEN, FONT(16));
  mkBtn(p, "MORE", 216, 168, 100, 66, cbGo, S_WIFIMORE, C_PURPLE, FONT(16));
  listSig[0] = 0;
  post(Cmd::WIFI_SCAN);                                              // opening the Wi-Fi screen refreshes the list
}
static void buildWifiMore(lv_obj_t* p) {
  mkHeader(p, "WI-FI MORE");
  wmForget = mkBtn(p, "FORGET", 4, 42, 312, 56, cbForget, 0, C_RED, FONT(16));
  wmAp     = mkBtn(p, "SETUP AP", 4, 104, 312, 56, cbAp, 0, C_ORANGE, FONT(16));
  mkBtn(p, "QR CODES", 4, 166, 312, 56, cbGo, S_QR, C_PURPLE, FONT(16));
}
static void buildQr(lv_obj_t* p) {
  lv_obj_add_flag(p, LV_OBJ_FLAG_CLICKABLE); lv_obj_add_event_cb(p, cbQrClose, LV_EVENT_CLICKED, nullptr);     // a tap anywhere closes it
  qrTitle = mkLabel(p, FONT(14), COL_CYAN, 6, 2, 308);
  lv_obj_t** qrs[2] = { &qrJoin, &qrOpen }; const int qx[2] = { 18, 182 };
  for (int i = 0; i < 2; i++) {
    lv_obj_t* q = lv_qrcode_create(p); *qrs[i] = q;
    lv_qrcode_set_size(q, 118); lv_qrcode_set_dark_color(q, lv_color_black()); lv_qrcode_set_light_color(q, lv_color_white());
    lv_obj_set_pos(q, qx[i], 42); lv_obj_set_style_border_color(q, lv_color_white(), 0); lv_obj_set_style_border_width(q, 6, 0);
    lv_obj_remove_flag(q, LV_OBJ_FLAG_CLICKABLE);
  }
  qrJoinCap = mkLabel(p, FONT(14), COL_VAL, 4, 178, 154); qrOpenCap = mkLabel(p, FONT(14), COL_VAL, 164, 178, 154);
  lv_obj_set_style_text_align(qrJoinCap, LV_TEXT_ALIGN_CENTER, 0); lv_obj_set_style_text_align(qrOpenCap, LV_TEXT_ALIGN_CENTER, 0);
  qrSig[0] = 0;
}
static void buildProfiles(lv_obj_t* p) {
  mkHeader(p, "PROFILES");
  pfInfo = mkLabel(p, FONT(14), COL_YEL, 6, 38, 308);
  lv_label_set_long_mode(pfInfo, LV_LABEL_LONG_CLIP);
  pfList = mkList(p, 4, 56, 312, 106);
  mkBtn(p, "USE", 4, 168, 100, 66, cbPfUse, 0, C_GREEN, FONT(16));
  mkBtn(p, "SAVE", 110, 168, 100, 66, cbPfSave, 0, C_BLUE, FONT(16));
  mkBtn(p, "MORE", 216, 168, 100, 66, cbGo, S_PROFOPT, C_PURPLE, FONT(16));
  pfSig[0] = 0;
}
static void buildProfOpt(lv_obj_t* p) {
  mkHeader(p, "PROFILE OPTIONS");
  pfoName = mkLabel(p, FONT(20), COL_YEL, 8, 42, 304);
  lv_label_set_long_mode(pfoName, LV_LABEL_LONG_CLIP);
  pfoAuto = mkBtn(p, "AUTO", 4, 84, 312, 66, cbPfAuto, 0, C_PURPLE, FONT(16));
  mkBtn(p, "DELETE", 4, 160, 312, 66, cbPfDel, 0, C_RED, FONT(16));
}
static void buildScreen(lv_obj_t* p) {
  mkHeader(p, "SCREEN");
  scVal = stepper(p, 42, 58, cbScMinus, cbScPlus);
  scNightBtn = mkBtn(p, "NIGHT", 4, 106, 150, 58, cbScNight, 0, C_PURPLE, FONT(16));
  scIdleBtn  = mkBtn(p, "AUTO DIM", 166, 106, 150, 58, cbScIdle, 0, C_BLUE, FONT(16));
  scAlertBtn = mkBtn(p, "WAKE ON CALL", 4, 172, 312, 60, cbScAlert, 0, C_GREEN, FONT(16));
}

static void build(int id) {
  lv_obj_t* old = cur;
  if (curId == S_CAL && id != S_CAL) calib::requestCancel();       // leaving the page: an unsaved result is dropped
  clearPtrs();
  cur = lv_obj_create(lv_screen_active());
  lv_obj_remove_style_all(cur);
  lv_obj_set_pos(cur, 0, 0); lv_obj_set_size(cur, W, H);
  lv_obj_remove_flag(cur, LV_OBJ_FLAG_SCROLLABLE);
  curId = id;
  refSig[0] = 0; nRef = 0;
  switch (id) {
    case S_MENU: buildMenu(cur); break;        case S_MORE: buildMore(cur); break;       case S_MODE: buildMode(cur); break;
    case S_HEARD: buildHeard(cur); break;      case S_LINK: buildLink(cur); break;       case S_RECENT: buildRecent(cur); break;
    case S_COMMON: buildCommon(cur); break;    case S_OPTS: buildOpts(cur); break;       case S_RADIO: buildRadio(cur); break;
    case S_PRESETS: buildPresets(cur); break;  case S_MODEM: buildModem(cur); break;    case S_WIFI: buildWifi(cur); break;
    case S_WIFIMORE: buildWifiMore(cur); break; case S_QR: buildQr(cur); break;         case S_PROFILES: buildProfiles(cur); break;
    case S_PROFOPT: buildProfOpt(cur); break;  case S_SCREEN: buildScreen(cur); break;
    case S_CAL: buildCal(cur); break;
#ifdef BOARD_WS2
    case S_POWER: buildPower(cur); break;
#endif
    default: curId = S_HOME; buildHome(cur); break;
  }
  if (old) lv_obj_delete_async(old);          // async: this may run inside the old screen's own button callback
  if (kbPanel) lv_obj_move_foreground(kbPanel);
  if (lockLayer) lv_obj_move_foreground(lockLayer);        // a page opened by command while locked stays locked
}

void showPage(int i) {                        // 0 HOME, 1 HEARD, 2 RADIO, 3 WIFI, 4 LINK
  static const int8_t map[5] = { S_HOME, S_HEARD, S_RADIO, S_WIFI, S_LINK };
  displayLock();
  hn = 0;
  build(map[(i < 0 || i > 4) ? 0 : i]);
  displayUnlock();
}
int currentPage() { return curId == S_HEARD ? 1 : curId == S_RADIO ? 2 : curId == S_WIFI ? 3 : curId == S_LINK ? 4 : 0; }

void init() {
  cmdQ = xQueueCreate(8, sizeof(Command));
  displayLock();
  initStyles();
  lv_display_t* disp = lv_display_get_default();
  lv_display_set_theme(disp, lv_theme_default_init(disp, lv_palette_main(LV_PALETTE_BLUE), lv_palette_main(LV_PALETTE_RED), true, FONT(16)));
  lv_obj_t* scr = lv_screen_active();
  lv_obj_set_style_bg_color(scr, lv_color_hex(0x03060D), 0);               // gradient background
  lv_obj_set_style_bg_grad_color(scr, lv_color_hex(0x0A1428), 0);
  lv_obj_set_style_bg_grad_dir(scr, LV_GRAD_DIR_VER, 0);
  lv_obj_set_style_pad_all(scr, 0, 0);
  lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
  build(S_HOME);
  if (savedLock()) setLocked(true);                  // locked before the restart
  displayUnlock();
}

// ── dynamic content ──
static void rebuildWifiList() {
  lv_obj_clean(wList);
  nRows = wifimgr::scanCount(); if (nRows > MAXROWS) nRows = MAXROWS;
  for (int i = 0; i < nRows; i++) {
    const wifimgr::ScanItem& it = wifimgr::scanItem(i);
    strlcpy(rowSsid[i], it.ssid, sizeof rowSsid[i]); rowOpen[i] = it.open; rowSaved[i] = it.saved;
    char t[96]; snprintf(t, sizeof t, "%.20s%s  %d dBm%s", it.ssid, it.open ? "" : " *", it.rssi, it.saved ? "  saved" : "");
    lv_obj_t* r = mkListRow(wList, t, cbRow, i);
    if (strcmp(it.ssid, wSel) == 0) hiRow(r);
  }
}

static int batteryPct() {                               // -1 = unknown or none
#ifdef BOARD_WS2
  const int early = power::est().early(), p = early >= 0 ? early : power::est().pct();
  return p >= 0 ? p : displayBatteryPct() < 0 ? -1 : 100;    // on USB / still settling: the header shows USB or -- instead
#else
  return displayBatteryPct();
#endif
}
static bool ysfMode() { const mmdvm::RfConfig& c = mmdvm::config(); return c.ysf && !c.dstar && !c.dmr; }
static dv::Link* dvl() { const mmdvm::RfConfig& c = mmdvm::config(); return c.p25 ? &dv::p25() : c.nxdn ? &dv::nxdn() : c.m17 ? &dv::m17() : nullptr; }
static const char* modeName(const mmdvm::RfConfig& c) { return c.p25 ? "P25" : c.nxdn ? "NXDN" : c.m17 ? "M17" : c.dmr ? "DMR" : (c.dstar && c.ysf) ? "D-STAR + YSF" : c.ysf ? "YSF" : "D-STAR"; }
static Col modeColor(const mmdvm::RfConfig& c) { return c.p25 ? C_RED : c.nxdn ? C_BLUE : c.m17 ? C_YELLOW : c.dmr ? C_ORANGE : c.ysf && !c.dstar ? C_PURPLE : (c.dstar && c.ysf) ? C_BLUE : C_GREEN; }

static void updateHome(uint32_t now, const mmdvm::Info& m, const mmdvm::RfConfig& c, bool alive, bool live, char* b, size_t bn) {
  // header: TX state chip and Wi-Fi
  if (echo::armed()) { snprintf(b, bn, "TX ARMED %um", (unsigned)(echo::armRemainingS() / 60 + 1)); btnColor(chipTx, C_RED); }
  else if ((dextra::linked() && c.dstar && !c.dmr) || (ysfnet::linked() && ysfMode()) || (c.dmr && dmrnet::connected()) || (dvl() && dvl()->linked())) { snprintf(b, bn, "TX live: linked"); btnColor(chipTx, C_GREEN); }
  else               { snprintf(b, bn, "RX only");                                                 btnColor(chipTx, C_BLUE); }
  btnText(chipTx, b);
  if (wifimgr::connected()) {
    const health::Net hn = health::internet(); const int hq = health::quality();
    if (health::anchor().rttMs >= 0) snprintf(b, bn, "%.8s %dms", wifimgr::ssid().c_str(), health::anchor().rttMs);
    else snprintf(b, bn, "%.10s %d", wifimgr::ssid().c_str(), wifimgr::rssi());
    lv_obj_set_style_text_color(lblWifi, (hn == health::Net::CAPTIVE || hn == health::Net::NONE) ? lv_color_hex(0xFF7A74) : hq == 3 ? lv_color_hex(0xFFB300) : hq == 2 ? lv_color_hex(0xE6F58A) : lv_color_hex(0x9CFFC0), 0);
  }
  else { snprintf(b, bn, "wifi %s", wifimgr::stateName()); lv_obj_set_style_text_color(lblWifi, lv_color_hex(0xFFD27A), 0); }
  setText(lblWifi, b);
  { const int bp = batteryPct();                      // battery level, between the Wi-Fi text and the TX chip
    lv_obj_set_width(lblWifi, bp < 0 ? 156 : 112);
    if (bp < 0) b[0] = 0; else snprintf(b, bn, "%d%%", bp);
#ifdef BOARD_WS2
    const int chg = power::est().chargePct();                                 // counted charge: shown on USB too, green while charging
    if (chg >= 0) snprintf(b, bn, "%s%d%%", power::est().synced() ? "" : "~", chg);
    else if (power::est().source() == power::Src::USB) strlcpy(b, "USB", bn); else if (power::est().early() >= 0) snprintf(b, bn, "~%d%%", bp); else if (bp >= 0 && power::est().pct() < 0) strlcpy(b, "--", bn);
#endif
    setText(lblBat, b);
    int lv = bp; bool in = false;
#ifdef BOARD_WS2
    if (power::est().chargePct() >= 0) { lv = power::est().chargePct(); in = power::est().currentOk() && power::est().ma() < -20; }
#endif
    lv_obj_set_style_text_color(lblBat, in ? lv_color_hex(0x4ADE80) : lv <= 15 ? lv_color_hex(0xFF7A74) : lv <= 30 ? lv_color_hex(0xFFB300) : lv_color_hex(0xFFFFFF), 0); }

  lv_color_t col = COL_TXT;
  if (echo::busy())                                   { snprintf(b, bn, "ECHO TX %d/%d", echo::txSent(), echo::txTotal()); col = COL_BAD; }
  else if (live && m.heardCount && m.activityMode == mmdvm::MODE_DSTAR && m.heard[0].isRf() && m.heard[0].mode == mmdvm::MODE_DSTAR) {
    const mmdvm::Heard& h = m.heard[0]; snprintf(b, bn, "RX %s%s%s", h.my, h.sfx[0] ? "/" : "", h.sfx); col = COL_OK;
  }
  else if (live && m.activityMode == mmdvm::MODE_YSF) { snprintf(b, bn, "RX YSF"); col = COL_OK; }
  else if (live && m.activityMode == mmdvm::MODE_DMR) {
    if (m.heardCount && m.heard[0].isRf() && m.heard[0].mode == mmdvm::MODE_DMR) snprintf(b, bn, "RX %s", m.heard[0].my); else snprintf(b, bn, "RX DMR");
    col = COL_OK;
  }
  else if (ysfMode() && ysfnet::linked() && ysfnet::lastCall().lastMs && now - ysfnet::lastCall().lastMs < 2500) {
    snprintf(b, bn, "REF %s", ysfnet::lastCall().src); col = COL_CYAN;
  }
  else if (dvl() && dvl()->linked() && dvl()->lastCall().lastMs && now - dvl()->lastCall().lastMs < 2500) {
    snprintf(b, bn, "REF %s", dvl()->lastCall().src); col = COL_CYAN;
  }
  else if (live && dvl() && m.heardCount && m.heard[0].isRf()) { snprintf(b, bn, "RX %s", m.heard[0].my); col = COL_OK; }
  else if (!c.dmr && !dvl() && dextra::linked() && dextra::lastCall().lastMs && now - dextra::lastCall().lastMs < 2500) {
    snprintf(b, bn, "REF %s%s%s", dextra::lastCall().my, dextra::lastCall().sfx[0] ? "/" : "", dextra::lastCall().sfx); col = COL_CYAN;
  }
  else if (c.dmr && dmrnet::connected() && dmrnet::lastCall().lastMs && now - dmrnet::lastCall().lastMs < 2500) {
    char nc[12]; if (dmrdb::lookup(dmrnet::lastCall().src, nc, sizeof nc)) snprintf(b, bn, "NET %s", nc); else snprintf(b, bn, "NET %lu", (unsigned long)dmrnet::lastCall().src); col = COL_CYAN;
  }
  else if (!alive)                                    { snprintf(b, bn, "NO MODEM"); col = COL_BAD; }
  else                                                { snprintf(b, bn, "Listening"); }
  setText(hBig, b); lv_obj_set_style_text_color(hBig, col, 0);
  const bool haveRssi = m.rssiRaw && m.rssiMs && now - m.rssiMs < 4000;
  {                                                          // a long callsign gets the whole width (no signal reading) and a smaller font, not cut off
    const int room = haveRssi ? 206 : 296;
    const lv_font_t* f = FONT(28);
    lv_point_t sz;
    lv_text_get_size(&sz, b, f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    if (sz.x > room) { f = FONT(20); lv_text_get_size(&sz, b, f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE); }
    if (sz.x > room) f = FONT(16);
    if (lv_obj_get_style_text_font(hBig, LV_PART_MAIN) != f) { lv_obj_set_style_text_font(hBig, f, 0); lv_obj_set_y(hBig, f == FONT(28) ? 4 : f == FONT(20) ? 9 : 11); }
    if (lv_obj_get_style_width(hBig, LV_PART_MAIN) != room) lv_obj_set_width(hBig, room);
  }
  if (haveRssi) { const int d = mmdvm::rssiDbm(m.rssiRaw); snprintf(b, bn, "%d dBm", d); setText(hRssi, b); lv_obj_set_style_text_color(hRssi, d >= -80 ? COL_OK : d >= -100 ? COL_WARN : COL_BAD, 0); }
  else setText(hRssi, "");
  if (c.dstar && !c.ysf && m.heardCount && m.heard[0].isRf() && m.heard[0].mode == mmdvm::MODE_DSTAR) {
    const mmdvm::Heard& h = m.heard[0];
    snprintf(b, bn, "%s to %s via %s  %lus", live ? "now" : "last", h.ur, h.rpt1, (unsigned long)((now - h.ms) / 1000));
  } else if (c.dmr && m.heardCount && m.heard[0].isRf() && m.heard[0].mode == mmdvm::MODE_DMR) {
    const mmdvm::Heard& h = m.heard[0];
    snprintf(b, bn, "%s to %s %s  %lus", live ? "now" : "last", h.ur, h.rpt1, (unsigned long)((now - h.ms) / 1000));
  } else if (dvl()) {
    snprintf(b, bn, "%.4f MHz  %s", (double)(c.rxHz + c.rxOffsetHz) / 1e6, modeName(c));
  } else if (c.dmr) {
    snprintf(b, bn, "%.4f MHz  DMR  CC%u", (double)(c.rxHz + c.rxOffsetHz) / 1e6, c.dmrColorCode);
  } else if (c.ysf && !c.dstar) {
    snprintf(b, bn, "%.4f MHz  YSF", (double)(c.rxHz + c.rxOffsetHz) / 1e6);
  } else snprintf(b, bn, "%.4f MHz  module %c", (double)(c.rxHz + c.rxOffsetHz) / 1e6, DSTAR_MODULE);
  setText(hSub, b); lv_obj_set_style_text_color(hSub, live ? COL_OK : COL_VAL, 0);
  const char* cfgTxt = m.cfg == mmdvm::CfgState::DONE ? "config OK" : m.cfg == mmdvm::CfgState::FAILED ? "CONFIG FAILED" : "configuring";
  snprintf(b, bn, "Modem %s  %s  %s", alive ? "answering" : "silent", m.gotStatus ? mmdvm::stateName(mmdvm::statusState()) : "-", cfgTxt);
  setText(hModem, b); lv_obj_set_style_text_color(hModem, (alive && m.cfg == mmdvm::CfgState::DONE) ? COL_OK : (!alive || m.cfg == mmdvm::CfgState::FAILED) ? COL_BAD : COL_WARN, 0);

  if (c.m17 && m.gotVersion && !mmdvm::modeSupported(dv::SEL_M17)) strlcpy(b, "M17 needs modem firmware 1.6 or newer", bn);
  else if (dvl()) snprintf(b, bn, "reflector: %s%s%s", dvl()->message(), dvl()->lastTxNote()[0] ? "  | " : "", dvl()->lastTxNote());
  else if (c.dmr) {                                               // the selected talkgroup first, so a long server name is what gets cut
    char tg[24]; if (dmrnet::talkgroup()) snprintf(tg, sizeof tg, "TG %lu", (unsigned long)dmrnet::talkgroup()); else strlcpy(tg, "default TGs", sizeof tg);
    snprintf(b, bn, "%s %s %s%s%s", tg, dmrnet::connected() ? "on" : "-", dmrnet::connected() ? dmrnet::targetName() : dmrnet::message(),
             dmrvoice::lastTxNote()[0] ? "  | " : "", dmrvoice::lastTxNote());
  }
  else if (ysfMode()) snprintf(b, bn, "reflector: %s%s%s", ysfnet::message(), ysfnet::lastTxNote()[0] ? "  | last call not sent: " : "", ysfnet::lastTxNote());
  else if (c.dstar && !c.ysf) snprintf(b, bn, "reflector: %s%s%s", dextra::message(), dextra::lastTxNote()[0] ? "  | last call not sent: " : "", dextra::lastTxNote());
  else snprintf(b, bn, "echo %s   recorded %d   header crc %s", echo::stateName(), echo::recorded(), echo::crcState() == 1 ? "ok" : echo::crcState() == -1 ? "BAD" : "?");
  bool netBad = false;
  {                                                          // internet trouble beats the link text; otherwise show the latency to the linked host
    const health::Net hn = health::internet();
    if (wifimgr::connected() && (hn == health::Net::CAPTIVE || hn == health::Net::NONE)) {
      snprintf(b, bn, "%s", hn == health::Net::CAPTIVE ? "CAPTIVE PORTAL: sign in on a phone, or use another network" : "NO INTERNET behind this Wi-Fi");
      netBad = true;
    } else if (!wifimgr::connected() && !wifimgr::apActive()) {
      const int rs = wifimgr::retryInSec();
      if (rs > 0) snprintf(b, bn, "NO WI-FI: %s (next try %d s)", wifimgr::lastMessage(), rs);
      else snprintf(b, bn, "NO WI-FI: %s", wifimgr::lastMessage());
      netBad = true;
    } else if (health::hostName()[0] && health::host().rttMs >= 0) {
      const size_t n = strlen(b);
      if (health::host().lossPct > 0) snprintf(b + n, bn - n, "   %d ms, %d%% lost", health::host().rttMs, health::host().lossPct);
      else snprintf(b + n, bn - n, "   %d ms", health::host().rttMs);
    }
  }
  setText(hEcho, b);
  const bool lk = dvl() ? dvl()->linked() : c.dmr ? dmrnet::connected() : ysfMode() ? ysfnet::linked() : dextra::linked();
  const bool wn = dvl() ? dvl()->wanted() : c.dmr ? dmrnet::enabled() : ysfMode() ? ysfnet::wanted() : dextra::wanted();
  lv_obj_set_style_text_color(hEcho, netBad ? COL_BAD : lk ? COL_OK : wn ? COL_WARN : COL_DIM, 0);
}

// HEARD: the calls since this start (live, from the modem), then older ones from the history kept in flash.
static calllog::Rec* hdHist = nullptr;
static int hdHistN = 0;
static void heardLoadHistory() {
  if (!hdHist) hdHist = (calllog::Rec*)ps_malloc(sizeof(calllog::Rec) * (HD_N + mmdvm::HEARD_N));
  hdHistN = 0;
  if (hdHist) calllog::each(HD_N + mmdvm::HEARD_N, [](const calllog::Rec& r, void*) { hdHist[hdHistN++] = r; }, nullptr);
}
static void heardShow(int i, uint8_t mode, const char* src, bool rf, long age, const char* call, const char* sfx, const char* to, const char* via, const char* rpt, unsigned frames, int dbm) {
  char b[96];
  if (i >= hdMade) { heardMakeRow(i); hdMade = i + 1; }
  lv_obj_remove_flag(hdRow[i], LV_OBJ_FLAG_HIDDEN);
  if (age < 0) snprintf(b, sizeof b, "%s earlier", src);             // s, m, h, d
  else if (age < 100) snprintf(b, sizeof b, "%s %lds", src, age); else if (age < 6000) snprintf(b, sizeof b, "%s %ldm", src, age / 60);
  else if (age < 360000L) snprintf(b, sizeof b, "%s %ldh", src, age / 3600); else snprintf(b, sizeof b, "%s %ldd", src, age / 86400);
  setText(hdAge[i], b);
  lv_obj_set_style_text_color(hdAge[i], rf ? COL_DIM : COL_CYAN, 0);
  snprintf(b, sizeof b, "%s%s%s", call, sfx[0] ? "/" : "", sfx); setText(hdCall[i], b);
  lv_obj_set_style_text_color(hdCall[i], mode == mmdvm::MODE_DMR ? lv_color_hex(0xFF9A3C) : mode == mmdvm::MODE_YSF ? lv_color_hex(0xC9A0FF) : mode == mmdvm::MODE_P25 ? lv_color_hex(0xFF8A80) : mode == mmdvm::MODE_NXDN ? lv_color_hex(0x80D8FF) : mode == mmdvm::MODE_M17 ? lv_color_hex(0xB9F6CA) : COL_YEL, 0);
  if (!rf && mode == mmdvm::MODE_DMR) snprintf(b, sizeof b, "%s  %s  %u fr", via, to, frames);
  else if (!rf) snprintf(b, sizeof b, "%s  %u fr", via, frames);
  else if (mode == mmdvm::MODE_DMR) snprintf(b, sizeof b, "%s  %s  %u fr", to, rpt, frames);
  else if (dbm) snprintf(b, sizeof b, "> %s  %u fr  %d dBm", to, frames, dbm);
  else snprintf(b, sizeof b, "> %s  %u fr", to, frames);
  setText(hdInfo[i], b); lv_obj_set_style_text_color(hdInfo[i], rf ? COL_VAL : COL_CYAN, 0);
  hdLinkMode[i] = (rf || mode == mmdvm::MODE_DMR) ? 0 : mode == mmdvm::MODE_YSF ? 2 : mode == mmdvm::MODE_P25 ? 4 : mode == mmdvm::MODE_NXDN ? 5 : mode == mmdvm::MODE_M17 ? 6 : 1;
  strlcpy(hdLinkVia[i], via, sizeof hdLinkVia[i]);
}
static void updateHeard(uint32_t now, const mmdvm::Info& m, char*, size_t) {
  static uint32_t seenRev = 0, seenMs = 0;
  const uint32_t rev = calllog::revision(), newest = m.heardCount ? m.heard[0].ms : 0;
  if (!hdMade || rev != seenRev || newest != seenMs) { heardLoadHistory(); seenRev = rev; seenMs = newest; }
  int n = 0;
  for (; n < m.heardCount && n < HD_N; n++) {
    const mmdvm::Heard& h = m.heard[n];
    heardShow(n, h.mode, h.src, h.isRf(), (long)((now - h.ms) / 1000), h.my, h.sfx, h.ur, h.via, h.rpt1, h.frames, h.rssi ? mmdvm::rssiDbm(h.rssi) : 0);
  }
  const time_t t = time(nullptr);
  bool used[mmdvm::HEARD_N] = {};                                   // a live call that is already in the flash history is not listed twice
  for (int k = 0; k < hdHistN && n < HD_N; k++) {
    const calllog::Rec& r = hdHist[k];
    bool dup = false;
    for (int j = 0; j < m.heardCount && !dup; j++)
      if (!used[j] && r.mode == m.heard[j].mode && r.frames == m.heard[j].frames && !strncmp(r.call, m.heard[j].my, sizeof r.call - 1)) dup = used[j] = true;
    if (dup) continue;
    const bool rf = (r.src & 0x0F) == 0;
    char to[16]; calllog::toText(r, to, sizeof to);
    const long age = (r.epoch && t > 1700000000 && (uint32_t)t >= r.epoch) ? (long)((uint32_t)t - r.epoch) : -1;
    heardShow(n++, r.mode, rf ? "RF" : (r.src & 0x0F) == 1 ? "REF" : "NET", rf, age, r.call, r.sfx, to, rf ? "" : r.via, rf ? r.via : "", r.frames, r.rssi);
  }
  for (int i = n; i < hdMade; i++) lv_obj_add_flag(hdRow[i], LV_OBJ_FLAG_HIDDEN);
  setText(hdNone, n ? "" : "nothing heard yet");
}

// RECENT: the reflectors / talkgroups used lately for the current mode. Rebuilt only when its content changes.
static void updateRecent(const mmdvm::RfConfig& c, char* b, size_t bn) {
  if (dvl()) {                                                      // P25 / NXDN / M17
    dv::Link& l = *dvl();
    const int rc = min(l.recentCount(), 8);
    char sig[200]; snprintf(sig, sizeof sig, "V%d:%s:", l.modeSel(), l.target());
    for (int i = 0; i < rc; i++) { strlcat(sig, l.recentCode(i), sizeof sig); strlcat(sig, ",", sizeof sig); }
    if (strcmp(sig, refSig) == 0) return;
    strlcpy(refSig, sig, sizeof refSig); lv_obj_clean(rcList); nRef = rc;
    for (int i = 0; i < nRef; i++) { strlcpy(rowRef[i], l.recentCode(i), sizeof rowRef[i]); mkListRow(rcList, l.recentLabel(i), cbRefRow, i); }
  } else if (c.dmr) {                                               // talkgroups
    const uint32_t tg = dmrnet::talkgroup();
    const int rc = min(dmrnet::recentCount(), 8);
    char sig[200]; int o = snprintf(sig, sizeof sig, "T:%lu", (unsigned long)tg);
    for (int i = 0; i < rc && o < (int)sizeof sig - 12; i++) o += snprintf(sig + o, sizeof sig - o, ",%lu", (unsigned long)dmrnet::recentTg(i));
    if (strcmp(sig, refSig) == 0) return;
    strlcpy(refSig, sig, sizeof refSig); lv_obj_clean(rcList); nRef = rc;
    for (int i = 0; i < nRef; i++) {
      snprintf(rowRef[i], sizeof rowRef[i], "%lu", (unsigned long)dmrnet::recentTg(i));
      snprintf(b, bn, "TG %s", rowRef[i]);
      lv_obj_t* r = mkListRow(rcList, b, cbRefRow, i);
      if (dmrnet::recentTg(i) == tg) hiRow(r);
    }
  } else {                                                          // D-STAR / YSF reflectors
    const bool ym = ysfMode();
    const char* tg = ym ? ysfnet::target() : dextra::target();
    const int rc = ym ? ysfnet::recentCount() : dextra::recentCount();
    char sig[200] = ""; strlcat(sig, ym ? "Y:" : "D:", sizeof sig);
    for (int i = 0; i < rc; i++) { strlcat(sig, ym ? ysfnet::recentCode(i) : dextra::recent(i), sizeof sig); strlcat(sig, ",", sizeof sig); }
    strlcat(sig, tg, sizeof sig);
    if (strcmp(sig, refSig) == 0) return;
    strlcpy(refSig, sig, sizeof refSig); lv_obj_clean(rcList); nRef = min(rc, 8);
    for (int i = 0; i < nRef; i++) {
      strlcpy(rowRef[i], ym ? ysfnet::recentCode(i) : dextra::recent(i), sizeof rowRef[i]);
      const char* label = ym ? ysfnet::recentLabel(i) : rowRef[i];
      lv_obj_t* r = mkListRow(rcList, label, cbRefRow, i);
      if (strcmp(label, tg) == 0) hiRow(r);
    }
  }
}

void update(uint32_t now) {
  static uint32_t last = 0;
  if (now - last < 150) return;
  last = now;
  // The caller read its clock BEFORE the modem bytes of this loop pass were handled, so a timestamp such as lastRxMs can be 1 ms newer
  // than that value. "now - lastRxMs" then wraps to about 49 days: the screen showed NO MODEM every few seconds. Read the clock again.
  now = millis();

  const mmdvm::Info& m = mmdvm::info();
  const mmdvm::RfConfig& c = mmdvm::config();
  char b[200];
  const size_t bn = sizeof b;

  displayLock();
  const bool alive = m.lastRxMs && (now - m.lastRxMs) < 3000;
  { static bool was = true; static uint32_t drops = 0;           // log every change of what the screen says about the modem
    if (m.gotVersion && alive != was) {
      if (!alive) Serial.printf("[modem] screen shows NO MODEM (#%lu): no frame for %lu ms\n", (unsigned long)++drops, (unsigned long)(now - m.lastRxMs));
      else Serial.println("[modem] answering again");
      was = alive;
    } }
  const bool live = m.activityMs && (now - m.activityMs) < 2500;

  {                                                              // the setup network just came up: show how to join it
    static bool apSeen = false;
    const bool ap = wifimgr::apActive();
    if (ap && !apSeen && curId != S_QR) go(S_QR);
    apSeen = ap;
  }

  switch (curId) {
    case S_HOME: updateHome(now, m, c, alive, live, b, bn); break;

    case S_MENU:
      snprintf(b, bn, "MODE: %s", (c.dstar && c.ysf) ? "BOTH" : modeName(c)); btnText(btnMode, b); btnColor(btnMode, modeColor(c));
      break;

    case S_MORE:
      btnText(btnArm, echo::armed() ? "DISARM TX" : "ARM TX"); btnColor(btnArm, echo::armed() ? C_RED : C_BLUE);
      hostdb::shortStatus(b, bn); setText(mLists, b);
      break;

    case S_HEARD: updateHeard(now, m, b, bn); break;

    case S_LINK: {
      if (dvl()) {                                                            // P25 / NXDN / M17 reflectors
        dv::Link& l = *dvl();
        setText(lStatus, l.message());
        lv_obj_set_style_text_color(lStatus, l.linked() ? COL_OK : l.wanted() ? COL_WARN : COL_CYAN, 0);
        setText(lTarget, l.target()[0] ? l.target() : "no reflector selected");
        btnText(btnRefLink, l.wanted() ? "UNLINK" : "LINK"); btnColor(btnRefLink, l.wanted() ? C_RED : C_GREEN);
      } else if (c.dmr) {                                                     // talkgroups
        const char* nt = dmrvoice::lastTxNote();
        snprintf(b, bn, "network: %s%s%s", dmrnet::message(), nt[0] ? "  | " : "", nt);
        setText(lStatus, b);
        lv_obj_set_style_text_color(lStatus, dmrnet::connected() ? COL_OK : dmrnet::enabled() ? COL_WARN : COL_CYAN, 0);
        const uint32_t tg = dmrnet::talkgroup();
        if (tg) snprintf(b, bn, "TG %lu", (unsigned long)tg); else strlcpy(b, "default talkgroups", bn);
        setText(lTarget, b);
        btnText(btnRefLink, dmrnet::enabled() ? "DISCONNECT" : "CONNECT"); btnColor(btnRefLink, dmrnet::enabled() ? C_RED : C_GREEN);
      } else {                                                                // D-STAR / YSF reflectors
        const bool ym = ysfMode();
        setText(lStatus, ym ? ysfnet::message() : dextra::message());
        lv_obj_set_style_text_color(lStatus, (ym ? ysfnet::linked() : dextra::linked()) ? COL_OK : (ym ? ysfnet::wanted() : dextra::wanted()) ? COL_WARN : COL_CYAN, 0);
        const char* tg = ym ? ysfnet::target() : dextra::target();
        setText(lTarget, tg[0] ? tg : "no reflector selected");
        const bool w = ym ? ysfnet::wanted() : dextra::wanted();
        btnText(btnRefLink, w ? "UNLINK" : "LINK"); btnColor(btnRefLink, w ? C_RED : C_GREEN);
      }
    } break;

    case S_RECENT: updateRecent(c, b, bn); break;

    case S_OPTS:
      if (c.dmr) { btnText(btnOptProto, "DEFAULT TALKGROUPS"); btnText(btnOptMod, dmrnet::universal() ? "UNIVERSAL CHANNEL: ON" : "UNIVERSAL CHANNEL: OFF"); btnColor(btnOptMod, dmrnet::universal() ? C_GREEN : C_PURPLE); }
      else if (c.m17) { if (dvl()) btnText(btnOptMod, dvl()->moduleLabel()); }
      else if (!c.p25 && !c.nxdn) {
        const bool ym = ysfMode();
        snprintf(b, bn, "PROTO: %s", ym ? ysfnet::protoName() : dextra::protoPrefix()); btnText(btnOptProto, b);
        if (ym) snprintf(b, bn, "%s", ysfnet::roomLabel()); else snprintf(b, bn, "MODULE: %c", dextra::module()); btnText(btnOptMod, b);
      }
      break;

    case S_RADIO:
      snprintf(b, bn, "%.4f MHz", (double)(c.rxHz + c.rxOffsetHz) / 1e6); setText(rFreq, b);
      snprintf(b, bn, "%s   power %d %%", modeName(c), c.powerPct); setText(rMode, b);
      snprintf(b, bn, "%d %%", c.powerPct); setText(rPwr, b);
      break;

    case S_CAL: {
      const calib::State cs = calib::state();
      const char* go = "START";
      if (!calib::supported()) {
        setText(calMsg, "Select a mode first."); setText(calBig, ""); setText(calInfo, "");
      } else if (calib::active()) {
        setText(calMsg, "Hold the PTT on your radio. If it times out, press it again at once.");
        snprintf(b, bn, "%+ld Hz", calib::offsetNow()); setText(calBig, b);
        snprintf(b, bn, "%s pass   good frames %d of %d", cs == calib::State::COARSE ? "first" : "second", calib::stepGood(), calib::stepAll()); setText(calInfo, b);
        go = "...";
      } else if (cs == calib::State::DONE) {
        setText(calMsg, "Done, you can release the PTT. SAVE keeps this offset.");
        snprintf(b, bn, "%+ld Hz", calib::result()); setText(calBig, b);
        snprintf(b, bn, "it was %+ld Hz", calib::previous()); setText(calInfo, b);
        go = "SAVE";
      } else if (cs == calib::State::FAILED) {
        setText(calMsg, calib::failure()); setText(calBig, ""); setText(calInfo, "the offset was not changed");
      } else {
        setText(calMsg, "Finds the best receive offset. Press and hold the PTT, then START. It takes one to two minutes.");
        snprintf(b, bn, "%+ld Hz", (long)c.rxOffsetHz); setText(calBig, b); setText(calInfo, "offset in use now");
      }
      btnText(calGoBtn, go);
      lv_obj_set_width(calBar, 304 * calib::progress() / 100);
    } break;

    case S_PRESETS: {
      const int cnt = presets::count();
      if (prSel >= cnt) prSel = -1;
      char sig[360]; int o = snprintf(sig, sizeof sig, "%d|%d", cnt, prSel);
      for (int i = 0; i < cnt && o < (int)sizeof sig - 40; i++) o += snprintf(sig + o, sizeof sig - o, "|%s,%lu,%u", presets::get(i).name, (unsigned long)presets::get(i).hz, presets::get(i).pwr);
      if (strcmp(sig, prSig) != 0) {
        strlcpy(prSig, sig, sizeof prSig);
        lv_obj_clean(prList);
        for (int i = 0; i < cnt; i++) {
          const presets::Preset& p = presets::get(i);
          snprintf(b, bn, "%.12s  %.4f  %u%%", p.name, p.hz / 1e6, p.pwr);
          lv_obj_t* r = mkListRow(prList, b, cbPrRow, i);
          if (i == prSel) hiRow(r);
        }
      }
    } break;

    case S_MODEM: {
      setText(mVer, m.gotVersion ? m.desc : "no version reply yet");
      snprintf(b, bn, "state %s   modes %02X   flags %02X", mmdvm::stateName(mmdvm::statusState()), mmdvm::statusModes(), mmdvm::statusFlags());
      setText(mStat, m.gotStatus ? b : "no status reply yet");
      snprintf(b, bn, "config %s  NAKs %lu  restarts %lu", m.cfg == mmdvm::CfgState::DONE ? "OK" : "not done", (unsigned long)m.naks, (unsigned long)m.reconfigs);
      setText(mCfg, b); lv_obj_set_style_text_color(mCfg, (m.cfg == mmdvm::CfgState::DONE && m.naks == 0) ? COL_OK : m.cfg == mmdvm::CfgState::DONE ? COL_WARN : COL_BAD, 0);
      if (dvl())
        snprintf(b, bn, "%s frames %lu  lost %lu", modeName(c), (unsigned long)(c.p25 ? m.p25Data : c.nxdn ? m.nxdnData : m.m17Data),
                 (unsigned long)(c.p25 ? m.p25Lost : c.nxdn ? m.nxdnLost : m.m17Lost));
      else if (c.dmr) snprintf(b, bn, "DMR frames %lu  slot 2 %lu  lost %lu", (unsigned long)m.dmrData, (unsigned long)m.dmrSlot2, (unsigned long)m.dmrLost);
      else if (c.ysf && !c.dstar) snprintf(b, bn, "YSF frames %lu  sync %lu  lost %lu", (unsigned long)m.ysfData, (unsigned long)m.ysfSync, (unsigned long)m.ysfLost);
      else snprintf(b, bn, "D-STAR hdr %lu voice %lu lost %lu", (unsigned long)m.dstarHdr, (unsigned long)m.dstarData, (unsigned long)m.dstarLost);
      setText(mCount, b);
      { const int bp = batteryPct();
        char bt[120]; if (bp < 0) strlcpy(bt, bootText, sizeof bt); else snprintf(bt, sizeof bt, "%s   battery %d%%%s", bootText, bp, displayCharging() ? " charging" : "");
        setText(mBoot, bt); }
      if (c.dmr) {
        btnText(btnNet, dmrnet::enabled() ? (dmrnet::connected() ? "NET: UP" : "NET: ...") : "NET: OFF");
        btnColor(btnNet, dmrnet::connected() ? C_GREEN : dmrnet::enabled() ? C_YELLOW : C_BLUE);
      } else {
        const bool w = dvl() ? dvl()->wanted() : ysfMode() ? ysfnet::wanted() : dextra::wanted(), l = dvl() ? dvl()->linked() : ysfMode() ? ysfnet::linked() : dextra::linked();
        btnText(btnNet, w ? (l ? "LINK: UP" : "LINK: ...") : "LINK: OFF");
        btnColor(btnNet, l ? C_GREEN : w ? C_YELLOW : C_BLUE);
      }
    } break;

    case S_WIFI: {
      if (wifimgr::connected()) snprintf(b, bn, "connected: %s  ip %s", wifimgr::ssid().c_str(), wifimgr::ip().toString().c_str());
      else snprintf(b, bn, "%s", wifimgr::lastMessage());
      setText(wStatus, b);
      char sig[600]; int n = snprintf(sig, sizeof sig, "%d|%s|", wifimgr::scanCount(), wSel);
      for (int i = 0; i < wifimgr::scanCount() && i < MAXROWS && n < (int)sizeof sig - 50; i++) {
        const wifimgr::ScanItem& it = wifimgr::scanItem(i);
        n += snprintf(sig + n, sizeof sig - n, "%s,%d,%d,%d;", it.ssid, it.open, it.saved, it.rssi / 10);
      }
      // Rebuild the list only when its structure changed AND nobody is touching the screen: rebuilding destroys the rows, which
      // would swallow a tap that is in progress.
      if (strcmp(sig, listSig) != 0 && lv_display_get_inactive_time(nullptr) > 500) { strlcpy(listSig, sig, sizeof listSig); rebuildWifiList(); }
    } break;

    case S_WIFIMORE:
      snprintf(b, bn, wSel[0] ? "FORGET  %.20s" : "FORGET (pick a network first)", wSel); btnText(wmForget, b);
      btnText(wmAp, wifimgr::apActive() ? "SETUP AP: ON" : "SETUP AP: OFF"); btnColor(wmAp, wifimgr::apActive() ? C_GREEN : C_ORANGE);
      break;

    case S_QR: {
      const bool ap = wifimgr::apActive();
      char sig[200]; snprintf(sig, sizeof sig, "%d|%s|%s|%d", ap, wifimgr::ip().toString().c_str(), wifimgr::apSsid(), wifimgr::connected());
      if (strcmp(sig, qrSig) != 0) {
        strlcpy(qrSig, sig, sizeof qrSig);
        char data[120], cap[160];
        if (ap) {
          snprintf(data, sizeof data, "WIFI:T:WPA;S:%s;P:%s;;", wifimgr::apSsid(), wifimgr::apPass());
          lv_qrcode_update(qrJoin, data, strlen(data)); lv_obj_remove_flag(qrJoin, LV_OBJ_FLAG_HIDDEN);
          snprintf(cap, sizeof cap, "1  Join this Wi-Fi%c%s%cpassword: %s", 10, wifimgr::apSsid(), 10, wifimgr::apPass());
        } else { lv_obj_add_flag(qrJoin, LV_OBJ_FLAG_HIDDEN); snprintf(cap, sizeof cap, "Setup network off%cWI-FI > MORE >%cSETUP AP", 10, 10); }
        setText(qrJoinCap, cap);
        if (ap) snprintf(data, sizeof data, "http://%s/", wifimgr::apIp().toString().c_str());
        else if (wifimgr::connected()) snprintf(data, sizeof data, "http://%s/", wifimgr::ip().toString().c_str());
        else data[0] = 0;
        if (data[0]) { lv_qrcode_update(qrOpen, data, strlen(data)); lv_obj_remove_flag(qrOpen, LV_OBJ_FLAG_HIDDEN); snprintf(cap, sizeof cap, "%s  Open the page%c%s", ap ? "2" : "", 10, data); }
        else { lv_obj_add_flag(qrOpen, LV_OBJ_FLAG_HIDDEN); snprintf(cap, sizeof cap, "Not connected to a network"); }
        setText(qrOpenCap, cap);
        setText(qrTitle, ap ? "Scan with the phone camera, in order. Tap to close." : "Scan to open the browser page. Tap to close.");
      }
    } break;

    case S_PROFILES: case S_PROFOPT: {
      const int cnt = profiles::count();
      if (pfSel >= cnt) pfSel = 0;
      if (curId == S_PROFOPT) {
        setText(pfoName, cnt ? profiles::get(pfSel).name : "no profiles yet");
        btnText(pfoAuto, cnt && profiles::get(pfSel).ssid[0] ? "AUTO: ON (tap to turn off)" : "AUTO: OFF (use on this Wi-Fi)");
        break;
      }
      char sig[400]; int o = snprintf(sig, sizeof sig, "%d|%d|%d", cnt, pfSel, wifimgr::connected());
      for (int i = 0; i < cnt && o < (int)sizeof sig - 80; i++) o += snprintf(sig + o, sizeof sig - o, "|%s,%u,%lu,%s,%s", profiles::get(i).name, profiles::get(i).mode, (unsigned long)profiles::get(i).hz, profiles::get(i).link, profiles::get(i).ssid);
      if (strcmp(sig, pfSig) != 0) {
        strlcpy(pfSig, sig, sizeof pfSig);
        if (cnt == 0) snprintf(b, bn, "None yet: set the unit up, then SAVE");
        else snprintf(b, bn, "Network: %s", wifimgr::connected() ? wifimgr::ssid().c_str() : "(none)");
        setText(pfInfo, b);
        lv_obj_clean(pfList);
        static const char* mn[] = {"?", "D-STAR", "YSF", "DMR", "P25", "NXDN", "M17", "?"};
        for (int i = 0; i < cnt; i++) {
          const profiles::Profile& p = profiles::get(i);
          snprintf(b, bn, "%.10s  %s %.3f%s%.10s", p.name, mn[p.mode & 7], p.hz / 1e6, p.ssid[0] ? " @" : "", p.ssid);
          lv_obj_t* r = mkListRow(pfList, b, cbPfRow, i);
          if (i == pfSel) hiRow(r);
        }
      }
    } break;

    case S_SCREEN: {
      snprintf(b, bn, "%d %%", screen::day()); setText(scVal, b);
      btnText(scNightBtn, screen::nightOn() ? "NIGHT: ON" : "NIGHT: OFF");
      const int is = screen::idleS();
      if (is == 0) snprintf(b, bn, "AUTO DIM: OFF"); else if (is < 60) snprintf(b, bn, "AUTO DIM: %d s", is); else snprintf(b, bn, "AUTO DIM: %d min", is / 60);
      btnText(scIdleBtn, b);
      btnText(scAlertBtn, screen::alertOn() ? "WAKE ON CALL: ON" : "WAKE ON CALL: OFF");
    } break;

#ifdef BOARD_WS2
    case S_POWER: updatePower(b, bn); break;
#endif

    default: break;
  }
  displayUnlock();
}

}  // namespace ui
