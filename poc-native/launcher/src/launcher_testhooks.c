/* launcher_testhooks.c - W939 V2: Definitionen der reinen Testhaken (Bedeutung: launcher_testhooks.h).
 * Nur im Test-/Entwickler-Launcher gebaut (SB_LAUNCHER_SELFTEST_SOURCES); der ausgelieferte Launcher hat statt der
 * Variablen feste Werte. Startwerte = "kein Test". Quelltext ASCII. */
#include "launcher_testhooks.h"

#if !(defined(SB_LAUNCHER_SELFTEST) && SB_LAUNCHER_SELFTEST)
#error launcher_testhooks.c gehoert nur in den Test-/Entwickler-Launcher (SB_LAUNCHER_SELFTEST=1)
#endif

/* allgemein */
int g_in_gui_selftest;
int g_confirm_auto;
char g_ucfg_test[1200];
/* Konto / Online */
char g_acc_dir_test[1200];
char g_onl_status_test[1200];
/* Fragen und Karten */
int g_sbcq_test;
int g_spq_test;
char g_spq_test_logs[1200];
int g_prq_test;
int g_prq_test_dir;
char g_prq_test_logs[1200];
const char *g_lq_test_ver;
int g_lq_test_pick[8];
int g_lq_test_npick;
char g_lq_test_log[2048];
int g_lq_test_loc_ready = -1;
int g_lq_test_busy = -1;
int g_intro_snd_test = -1;
int g_xmas_test = -1;
/* Linux/Wine */
int g_lx_sim_wine;
const char *g_lx_test_unix;
const wchar_t *g_lxs_sim_root;
int g_lxs_sim_proton = -1;
const wchar_t *g_lxs_sim_bridge;
const char *g_lxs_sim_bridge_unix;
int g_lxs_sim_br_rc = 99;
int g_lxs_sim_br_state;
/* Library / VT-Konfiguration / Austausch */
wchar_t g_wpl_test_table[600];
wchar_t g_wpl_test_hdd[600];
int g_wpl_test_running = -1;
int g_wpl_confirm_auto = -1;
wchar_t g_wpx_test_dir[600];
wchar_t g_wpx_test_open[600];
wchar_t g_wpx_test_save[600];
int g_wpx_test_src = -1;
int g_wpx_test_pin;
int g_wpx_test_sel_on;
unsigned char g_wpx_test_sel[LWJ_MAXSETS];
int g_mlib_test_pick = -1;
int g_mlib_test_choice = -1;
wchar_t g_mlib_test_data[600];
/* Hangar */
wchar_t g_hg_test_open[600];
wchar_t g_hg_test_save[600];
wchar_t g_hg_test_rom[600];
char g_hg_test_tag[16];
int g_hg_test_running = -1;
int g_hg_test_confirm = -1;
int g_hg_test_leave = -1;
int g_hg_test_fail_write;
wchar_t g_ins_test_pack[600];
wchar_t g_ins_test_hdd[1024];
/* W939 V8 */
const lr_env_t *g_env_fix;
int g_dlg_auto;
int g_intro_force_reduced = -1;
int g_save_test_busy = -1;
int g_dg_test;
int g_lnrq_test_running = -1;
int g_lst_rt_sim = -1;
int g_cx_confirm_auto = -1;
int g_gbc_sync;
int g_mlib_test_trash = 1;
void (*g_mlib_test_menu)(void);
long long g_cp_now_fix;
long long g_tr_now_fix;
int g_cw_dry, g_cw_dry_n, g_cp_dry, g_cp_dry_n, g_tr_dry, g_tr_dry_n;
int g_hubl_dry, g_hubl_dry_n, g_nrq_fl_dry, g_nrq_fl_dry_n, g_camp_dry, g_camp_dry_n, g_snp_dry, g_snp_dry_n;
