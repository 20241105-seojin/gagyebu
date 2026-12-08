/*
 * 가계부 - GTK3 GUI
 *
 * 탭 구성: 대시보드 / 수입·지출 / 카테고리 설정 / 비상금 / 리포트
 * 빌드: make  (gcc ... $(pkg-config --cflags --libs gtk+-3.0))
 */
#define _POSIX_C_SOURCE 200809L
#include <gtk/gtk.h>
#include <stdlib.h>
#include <string.h>

#include "core.h"

static Ledger L;
static char today[DATE_LEN];

/* 위젯 */
static GtkWidget *win, *statusbar_label, *notebook;
/* 대시보드 */
static GtkWidget *card_balance, *card_daily, *card_pred, *card_reserve, *card_saving, *card_elapsed;
static GtkWidget *warn_label, *cat_list;
/* 수입·지출 */
static GtkWidget *tx_date, *tx_kind, *tx_cat, *tx_amount, *tx_memo, *tx_view, *tx_filter;
static GtkListStore *tx_store;
/* 카테고리 */
static GtkWidget *cat_view, *cat_name, *cat_type, *cat_budget, *cat_day, *set_warn, *set_danger, *set_reserve;
static GtkListStore *cat_store;
static char sel_cat[NAME_LEN] = ""; /* 목록에서 선택한 카테고리 이름 */
/* 비상금 */
static GtkWidget *res_summary, *res_bar, *res_uses;
static GtkListStore *res_store;
/* 리포트 */
static GtkTextBuffer *report_buf;

enum { TX_DATE, TX_KIND, TX_CAT, TX_AMOUNT_TEXT, TX_MEMO, TX_AMOUNT, TX_NCOL };
enum { C_NAME, C_TYPE, C_BUDGET_TEXT, C_DAY, C_BUDGET, C_NCOL };
enum { R_MONTH, R_ALLOC, R_SAVED, R_USED, R_BALANCE, R_NCOL };

static void refresh_all(void);

/* ============ 공통 ============ */

static void set_status(const char *fmt, ...)
{
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    gtk_label_set_text(GTK_LABEL(statusbar_label), buf);
}

static void error_dialog(const char *msg)
{
    GtkWidget *d = gtk_message_dialog_new(GTK_WINDOW(win), GTK_DIALOG_MODAL, GTK_MESSAGE_WARNING,
                                          GTK_BUTTONS_OK, "%s", msg);
    gtk_dialog_run(GTK_DIALOG(d));
    gtk_widget_destroy(d);
}

static gboolean confirm_dialog(const char *msg)
{
    GtkWidget *d = gtk_message_dialog_new(GTK_WINDOW(win), GTK_DIALOG_MODAL, GTK_MESSAGE_QUESTION,
                                          GTK_BUTTONS_YES_NO, "%s", msg);
    int r = gtk_dialog_run(GTK_DIALOG(d));
    gtk_widget_destroy(d);
    return r == GTK_RESPONSE_YES;
}

/* "12,000" 처럼 쉼표가 있어도 숫자만 읽는다 */
static long parse_money(const char *s)
{
    long v = 0;
    int any = 0;
    while (*s) {
        if (*s >= '0' && *s <= '9') {
            v = v * 10 + (*s - '0');
            any = 1;
            s++;
        } else if (*s == ',' || *s == ' ') {
            s++;
        } else if (strncmp(s, "원", strlen("원")) == 0) {
            s += strlen("원");
        } else {
            return -1;
        }
    }
    return any ? v : -1;
}

static void save_ledger(void)
{
    if (ledger_save(&L) != 0) error_dialog("데이터 파일을 저장하지 못했어요.");
}

static GtkWidget *labeled(GtkWidget *grid, int row, const char *text, GtkWidget *w)
{
    GtkWidget *l = gtk_label_new(text);
    gtk_widget_set_halign(l, GTK_ALIGN_END);
    gtk_grid_attach(GTK_GRID(grid), l, 0, row, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), w, 1, row, 1, 1);
    gtk_widget_set_hexpand(w, TRUE);
    return w;
}

static GtkWidget *make_card(const char *title, GtkWidget **value_out)
{
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_style_context_add_class(gtk_widget_get_style_context(box), "card");
    GtkWidget *t = gtk_label_new(title);
    gtk_style_context_add_class(gtk_widget_get_style_context(t), "card-title");
    gtk_widget_set_halign(t, GTK_ALIGN_START);
    GtkWidget *v = gtk_label_new("-");
    gtk_style_context_add_class(gtk_widget_get_style_context(v), "card-value");
    gtk_widget_set_halign(v, GTK_ALIGN_START);
    gtk_label_set_use_markup(GTK_LABEL(v), TRUE);
    gtk_box_pack_start(GTK_BOX(box), t, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), v, FALSE, FALSE, 0);
    *value_out = v;
    return box;
}

static GtkWidget *scrolled(GtkWidget *child)
{
    GtkWidget *sw = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sw), GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
    gtk_container_add(GTK_CONTAINER(sw), child);
    gtk_widget_set_vexpand(sw, TRUE);
    return sw;
}

static void add_text_column(GtkWidget *view, const char *title, int col, int sort_col, gboolean right)
{
    GtkCellRenderer *r = gtk_cell_renderer_text_new();
    if (right) g_object_set(r, "xalign", 1.0, NULL);
    GtkTreeViewColumn *c = gtk_tree_view_column_new_with_attributes(title, r, "text", col, NULL);
    gtk_tree_view_column_set_resizable(c, TRUE);
    gtk_tree_view_column_set_min_width(c, right ? 110 : 80);
    if (sort_col >= 0) gtk_tree_view_column_set_sort_column_id(c, sort_col); /* 제목 클릭으로 정렬 */
    gtk_tree_view_append_column(GTK_TREE_VIEW(view), c);
    /* 마지막으로 추가된 열이 남은 폭을 채우게 한다 */
    GList *cols = gtk_tree_view_get_columns(GTK_TREE_VIEW(view));
    for (GList *k = cols; k; k = k->next) gtk_tree_view_column_set_expand(GTK_TREE_VIEW_COLUMN(k->data), k->next == NULL);
    g_list_free(cols);
}

/* ============ 대시보드 ============ */

static const char *status_css(Status s)
{
    switch (s) {
    case ST_SAFE: return "safe";
    case ST_CAUTION: return "caution";
    case ST_DANGER: return "danger";
    case ST_OVER: return "over";
    default: return "neutral";
    }
}

static void refresh_dashboard(const Analysis *A)
{
    char b1[32], b2[32], m[512];

    snprintf(m, sizeof m, "<span size='x-large' weight='bold'>%s원</span>\n수입 %s원", won(A->balance, b1, sizeof b1),
             won(A->income, b2, sizeof b2));
    gtk_label_set_markup(GTK_LABEL(card_balance), m);

    snprintf(m, sizeof m, "<span size='x-large' weight='bold'>%s원</span>\n현재 하루 평균 %s원",
             won(A->daily_recommend, b1, sizeof b1), won(A->daily_avg, b2, sizeof b2));
    gtk_label_set_markup(GTK_LABEL(card_daily), m);

    const char *color = A->month_end_pred > A->total_budget ? "#d03b3b" : "#2e9e5b";
    snprintf(m, sizeof m, "<span size='x-large' weight='bold' foreground='%s'>%s원</span>\n예산 %s원", color,
             won(A->month_end_pred, b1, sizeof b1), won(A->total_budget, b2, sizeof b2));
    gtk_label_set_markup(GTK_LABEL(card_pred), m);

    snprintf(m, sizeof m, "<span size='x-large' weight='bold'>%s원</span>\n이번 달 사용 %s원",
             won(A->reserve_now, b1, sizeof b1), won(A->irr_spent, b2, sizeof b2));
    gtk_label_set_markup(GTK_LABEL(card_reserve), m);

    snprintf(m, sizeof m, "<span size='x-large' weight='bold'>%.0f%%</span>\n예상 초과 %s원", A->saving_rate,
             won(A->pred_overspend, b1, sizeof b1));
    gtk_label_set_markup(GTK_LABEL(card_saving), m);

    snprintf(m, sizeof m, "<span size='x-large' weight='bold'>%d / %d일</span>\n경과율 %.1f%%, 남은 %d일", A->day,
             A->days_in_month, A->elapsed, A->remaining_days);
    gtk_label_set_markup(GTK_LABEL(card_elapsed), m);

    /* 경고 */
    GString *w = g_string_new(NULL);
    if (A->nwarn == 0) g_string_append(w, "✅ 경고 없음 — 잘 관리하고 있어요!");
    for (int i = 0; i < A->nwarn; i++) {
        char *esc = g_markup_escape_text(A->warnings[i], -1);
        g_string_append_printf(w, "%s%s", i ? "\n" : "", esc);
        g_free(esc);
    }
    gtk_label_set_markup(GTK_LABEL(warn_label), w->str);
    g_string_free(w, TRUE);

    /* 카테고리 상태 목록 다시 만들기 */
    GList *kids = gtk_container_get_children(GTK_CONTAINER(cat_list));
    for (GList *k = kids; k; k = k->next) gtk_widget_destroy(GTK_WIDGET(k->data));
    g_list_free(kids);

    for (int i = 0; i < A->nstats; i++) {
        const CatStat *s = &A->stats[i];
        GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
        gtk_widget_set_margin_top(row, 4);
        gtk_widget_set_margin_bottom(row, 4);

        char name[160];
        snprintf(name, sizeof name, "%s  %s", s->cat->name, cat_type_name(s->cat->type));
        GtkWidget *nl = gtk_label_new(name);
        gtk_widget_set_size_request(nl, 220, -1);
        gtk_widget_set_halign(nl, GTK_ALIGN_START);
        gtk_label_set_xalign(GTK_LABEL(nl), 0);

        GtkWidget *bar = gtk_progress_bar_new();
        double frac = s->cat->budget > 0 ? (double)s->spent / s->cat->budget : 0;
        gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(bar), frac > 1 ? 1 : frac);
        char txt[128];
        snprintf(txt, sizeof txt, "%s / %s원 (%.0f%%)", won(s->spent, b1, sizeof b1), won(s->cat->budget, b2, sizeof b2),
                 s->usage);
        gtk_progress_bar_set_text(GTK_PROGRESS_BAR(bar), txt);
        gtk_progress_bar_set_show_text(GTK_PROGRESS_BAR(bar), TRUE);
        gtk_widget_set_hexpand(bar, TRUE);
        gtk_widget_set_valign(bar, GTK_ALIGN_CENTER);

        char st[96];
        const char *cls;
        if (s->cat->type == CAT_VARIABLE) {
            snprintf(st, sizeof st, "%s %s", status_icon(s->status), status_name(s->status));
            cls = status_css(s->status);
        } else if (s->cat->type == CAT_FIXED) {
            if (s->paid) snprintf(st, sizeof st, "✔ 결제완료");
            else snprintf(st, sizeof st, "📅 %d일 결제", s->cat->day);
            cls = "neutral";
        } else {
            snprintf(st, sizeof st, "💰 비상금");
            cls = "reserve";
        }
        gtk_style_context_add_class(gtk_widget_get_style_context(bar), cls);
        GtkWidget *sl = gtk_label_new(st);
        gtk_widget_set_size_request(sl, 110, -1);
        gtk_label_set_xalign(GTK_LABEL(sl), 0);

        gtk_box_pack_start(GTK_BOX(row), nl, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(row), bar, TRUE, TRUE, 0);
        gtk_box_pack_start(GTK_BOX(row), sl, FALSE, FALSE, 0);
        gtk_list_box_insert(GTK_LIST_BOX(cat_list), row, -1);
    }
    gtk_widget_show_all(cat_list);
}

static GtkWidget *build_dashboard(void)
{
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_container_set_border_width(GTK_CONTAINER(box), 12);

    GtkWidget *grid = gtk_grid_new();
    gtk_grid_set_column_spacing(GTK_GRID(grid), 10);
    gtk_grid_set_row_spacing(GTK_GRID(grid), 10);
    gtk_grid_set_column_homogeneous(GTK_GRID(grid), TRUE);
    gtk_grid_attach(GTK_GRID(grid), make_card("이번 달 잔액", &card_balance), 0, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), make_card("하루 권장 지출액", &card_daily), 1, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), make_card("월말 예상 지출", &card_pred), 2, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), make_card("비상금 잔액", &card_reserve), 0, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), make_card("예상 적립 달성률", &card_saving), 1, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), make_card("이번 달 진행", &card_elapsed), 2, 1, 1, 1);
    gtk_box_pack_start(GTK_BOX(box), grid, FALSE, FALSE, 0);

    GtkWidget *wf = gtk_frame_new(" 경고·상황 판단 ");
    warn_label = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(warn_label), 0);
    gtk_label_set_line_wrap(GTK_LABEL(warn_label), TRUE);
    gtk_widget_set_margin_start(warn_label, 10);
    gtk_widget_set_margin_end(warn_label, 10);
    gtk_widget_set_margin_top(warn_label, 6);
    gtk_widget_set_margin_bottom(warn_label, 8);
    gtk_style_context_add_class(gtk_widget_get_style_context(warn_label), "warn");
    gtk_container_add(GTK_CONTAINER(wf), warn_label);
    gtk_box_pack_start(GTK_BOX(box), wf, FALSE, FALSE, 0);

    GtkWidget *cf = gtk_frame_new(" 카테고리별 상태 (예산 사용률 vs 이번 달 경과율) ");
    cat_list = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(cat_list), GTK_SELECTION_NONE);
    gtk_container_set_border_width(GTK_CONTAINER(cat_list), 6);
    gtk_container_add(GTK_CONTAINER(cf), scrolled(cat_list));
    gtk_box_pack_start(GTK_BOX(box), cf, TRUE, TRUE, 0);
    return box;
}

/* ============ 수입·지출 ============ */

static void fill_tx_categories(void)
{
    gboolean income = gtk_combo_box_get_active(GTK_COMBO_BOX(tx_kind)) == 1;
    gchar *prev = g_strdup(gtk_combo_box_get_active_id(GTK_COMBO_BOX(tx_cat)));
    gtk_combo_box_text_remove_all(GTK_COMBO_BOX_TEXT(tx_cat));
    for (int i = 0; i < L.ncat; i++) {
        const Category *c = &L.cats[i];
        if ((c->type == CAT_INCOME) != income) continue;
        char label[128];
        snprintf(label, sizeof label, "%s  [%s]", c->name, cat_type_name(c->type));
        gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(tx_cat), c->name, label);
    }
    if (!prev || !gtk_combo_box_set_active_id(GTK_COMBO_BOX(tx_cat), prev))
        gtk_combo_box_set_active(GTK_COMBO_BOX(tx_cat), 0);
    g_free(prev);
}

static void on_kind_changed(GtkComboBox *c, gpointer u)
{
    (void)c;
    (void)u;
    fill_tx_categories();
}

static GtkWidget *tx_kind_filter, *tx_sum_label; /* 구분 필터, 합계 표시 */
static int filling_months = 0;                   /* 기간 목록을 채우는 중인지 */

/* 기간 선택 목록 채우기: 전체 기간 + 이번 달 + 기록이 있는 달들 */
static void fill_month_filter(void)
{
    gchar *prev = g_strdup(gtk_combo_box_get_active_id(GTK_COMBO_BOX(tx_filter)));
    char cur[MONTH_LEN], last[MONTH_LEN] = "", label[64];
    cm_month_of(today, cur);

    filling_months = 1;
    gtk_combo_box_text_remove_all(GTK_COMBO_BOX_TEXT(tx_filter));
    gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(tx_filter), "all", "전체 기간");
    snprintf(label, sizeof label, "%s (이번 달)", cur);
    gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(tx_filter), cur, label);
    for (int i = L.ntx - 1; i >= 0; i--) { /* 최신 달부터 */
        char m[MONTH_LEN];
        cm_month_of(L.txs[i].date, m);
        if (strcmp(m, last) == 0) continue; /* 같은 달은 한 번만 */
        snprintf(last, sizeof last, "%s", m);
        if (strcmp(m, cur) == 0) continue;  /* 이번 달은 이미 넣음 */
        gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(tx_filter), m, m);
    }
    if (!prev || !gtk_combo_box_set_active_id(GTK_COMBO_BOX(tx_filter), prev))
        gtk_combo_box_set_active_id(GTK_COMBO_BOX(tx_filter), cur);
    filling_months = 0;
    g_free(prev);
}

static void refresh_tx_list(void)
{
    char b1[32], b2[32], b3[32], msg[200];
    const char *period = gtk_combo_box_get_active_id(GTK_COMBO_BOX(tx_filter)); /* "all" 또는 "YYYY-MM" */
    int kind = gtk_combo_box_get_active(GTK_COMBO_BOX(tx_kind_filter));        /* 0 전체, 1 수입, 2 지출 */
    int all = (period == NULL || strcmp(period, "all") == 0);
    long in = 0, out = 0;
    int n = 0;

    gtk_list_store_clear(tx_store);
    for (int i = L.ntx - 1; i >= 0; i--) { /* 최신 거래가 위로 */
        const Transaction *t = &L.txs[i];
        if (!all && strncmp(t->date, period, 7) != 0) continue;
        if (kind == 1 && !t->is_income) continue;
        if (kind == 2 && t->is_income) continue;
        GtkTreeIter it;
        gtk_list_store_append(tx_store, &it);
        gtk_list_store_set(tx_store, &it, TX_DATE, t->date, TX_KIND, t->is_income ? "수입" : "지출", TX_CAT,
                           t->category, TX_AMOUNT_TEXT, won(t->amount, b1, sizeof b1), TX_MEMO, t->memo, TX_AMOUNT,
                           (gint64)t->amount, -1);
        if (t->is_income) in += t->amount;
        else out += t->amount;
        n++;
    }
    snprintf(msg, sizeof msg, "%d건  |  수입 %s원  |  지출 %s원  |  차액 %s원", n, won(in, b1, sizeof b1),
             won(out, b2, sizeof b2), won(in - out, b3, sizeof b3));
    gtk_label_set_text(GTK_LABEL(tx_sum_label), msg);
}

static void on_filter_changed(GtkComboBox *c, gpointer u)
{
    (void)c;
    (void)u;
    if (filling_months) return; /* 목록을 채우는 중에는 무시 */
    refresh_tx_list();
}

static void on_tx_save(GtkButton *b, gpointer u)
{
    (void)b;
    (void)u;
    Transaction t = {0};
    const char *date = gtk_entry_get_text(GTK_ENTRY(tx_date));
    const char *cat = gtk_combo_box_get_active_id(GTK_COMBO_BOX(tx_cat));
    long amount = parse_money(gtk_entry_get_text(GTK_ENTRY(tx_amount)));

    if (!cm_valid_date(date)) { error_dialog("날짜는 YYYY-MM-DD 형식으로 입력해 주세요. 예) 2026-12-03"); return; }
    if (!cat) { error_dialog("카테고리를 골라 주세요. 카테고리 설정 탭에서 만들 수 있어요."); return; }
    if (amount <= 0) { error_dialog("금액을 숫자로 입력해 주세요. 예) 8500"); return; }

    ledger_reload(&L); /* cron 이 그사이 기록했을 수 있으니 다시 읽고 추가 */
    snprintf(t.date, DATE_LEN, "%s", date);
    t.is_income = gtk_combo_box_get_active(GTK_COMBO_BOX(tx_kind)) == 1;
    snprintf(t.category, NAME_LEN, "%s", cat);
    t.amount = amount;
    snprintf(t.memo, MEMO_LEN, "%s", gtk_entry_get_text(GTK_ENTRY(tx_memo)));

    int ci = ledger_find_cat(&L, cat);
    char msg[256] = "";
    if (ci >= 0 && L.cats[ci].type == CAT_IRREGULAR) {
        Analysis A;
        char b1[32];
        analyze(&L, today, &A);
        if (amount > A.reserve_now) {
            snprintf(msg, sizeof msg, "비상금 잔액(%s원)보다 큰 지출이에요.\n그래도 저장할까요?", won(A.reserve_now, b1, sizeof b1));
            analysis_free(&A);
            if (!confirm_dialog(msg)) return;
            snprintf(msg, sizeof msg, " ⚠️ 비상금 부족");
        } else {
            analysis_free(&A);
            snprintf(msg, sizeof msg, " 💰 비상금에서 처리 (이번 달 예산 초과 경고에는 포함 안 됨)");
        }
    }

    if (ledger_add_tx(&L, &t) < 0) { error_dialog("저장하지 못했어요."); return; }
    save_ledger();
    gtk_entry_set_text(GTK_ENTRY(tx_amount), "");
    gtk_entry_set_text(GTK_ENTRY(tx_memo), "");
    char b1[32];
    set_status("저장: %s %s %s원%s", t.date, t.category, won(t.amount, b1, sizeof b1), msg);
    refresh_all();
}

static void on_tx_delete(GtkButton *b, gpointer u)
{
    (void)b;
    (void)u;
    GtkTreeSelection *sel = gtk_tree_view_get_selection(GTK_TREE_VIEW(tx_view));
    GtkTreeModel *model;
    GtkTreeIter it;
    if (!gtk_tree_selection_get_selected(sel, &model, &it)) { error_dialog("삭제할 내역을 목록에서 선택해 주세요."); return; }
    gchar *date, *kind, *cat, *memo;
    gint64 amount;
    gtk_tree_model_get(model, &it, TX_DATE, &date, TX_KIND, &kind, TX_CAT, &cat, TX_MEMO, &memo, TX_AMOUNT, &amount, -1);

    char q[300], b1[32];
    snprintf(q, sizeof q, "%s %s %s원 (%s)\n이 내역을 삭제할까요?", date, cat, won((long)amount, b1, sizeof b1), memo);
    if (confirm_dialog(q)) {
        ledger_reload(&L);
        for (int i = 0; i < L.ntx; i++) {
            const Transaction *t = &L.txs[i];
            if (!strcmp(t->date, date) && !strcmp(t->category, cat) && !strcmp(t->memo, memo) &&
                t->amount == (long)amount && t->is_income == !strcmp(kind, "수입")) {
                ledger_del_tx(&L, i);
                save_ledger();
                set_status("삭제했어요: %s %s", date, cat);
                break;
            }
        }
        refresh_all();
    }
    g_free(date);
    g_free(kind);
    g_free(cat);
    g_free(memo);
}

/* ---- 내역 수정 ---- */
static Transaction sel_tx;  /* 목록에서 선택한 내역 (수정 전 값) */
static int has_sel_tx = 0;

/* 목록에서 내역을 클릭하면 위쪽 입력칸에 내용을 채운다 */
static void on_tx_selected(GtkTreeSelection *sel, gpointer u)
{
    (void)u;
    GtkTreeModel *model;
    GtkTreeIter it;
    if (!gtk_tree_selection_get_selected(sel, &model, &it)) { has_sel_tx = 0; return; }
    gchar *date, *kind, *cat, *memo;
    gint64 amount;
    gtk_tree_model_get(model, &it, TX_DATE, &date, TX_KIND, &kind, TX_CAT, &cat, TX_MEMO, &memo, TX_AMOUNT, &amount, -1);

    memset(&sel_tx, 0, sizeof sel_tx);
    snprintf(sel_tx.date, DATE_LEN, "%s", date);
    sel_tx.is_income = !strcmp(kind, "수입");
    snprintf(sel_tx.category, NAME_LEN, "%s", cat);
    sel_tx.amount = (long)amount;
    snprintf(sel_tx.memo, MEMO_LEN, "%s", memo);
    has_sel_tx = 1;

    char a[32];
    gtk_entry_set_text(GTK_ENTRY(tx_date), sel_tx.date);
    gtk_combo_box_set_active(GTK_COMBO_BOX(tx_kind), sel_tx.is_income ? 1 : 0);
    gtk_combo_box_set_active_id(GTK_COMBO_BOX(tx_cat), sel_tx.category);
    snprintf(a, sizeof a, "%ld", sel_tx.amount);
    gtk_entry_set_text(GTK_ENTRY(tx_amount), a);
    gtk_entry_set_text(GTK_ENTRY(tx_memo), sel_tx.memo);
    g_free(date);
    g_free(kind);
    g_free(cat);
    g_free(memo);
}

/* [선택 수정] 버튼: 원래 내역을 지우고 입력칸의 내용으로 다시 추가 */
static void on_tx_edit(GtkButton *b, gpointer u)
{
    (void)b;
    (void)u;
    if (!has_sel_tx) { error_dialog("수정할 내역을 목록에서 먼저 선택해 주세요."); return; }
    const char *date = gtk_entry_get_text(GTK_ENTRY(tx_date));
    const char *cat = gtk_combo_box_get_active_id(GTK_COMBO_BOX(tx_cat));
    long amount = parse_money(gtk_entry_get_text(GTK_ENTRY(tx_amount)));
    if (!cm_valid_date(date)) { error_dialog("날짜는 YYYY-MM-DD 형식으로 입력해 주세요."); return; }
    if (!cat) { error_dialog("카테고리를 골라 주세요."); return; }
    if (amount <= 0) { error_dialog("금액을 숫자로 입력해 주세요."); return; }

    Transaction t = {0};
    snprintf(t.date, DATE_LEN, "%s", date);
    t.is_income = gtk_combo_box_get_active(GTK_COMBO_BOX(tx_kind)) == 1;
    snprintf(t.category, NAME_LEN, "%s", cat);
    t.amount = amount;
    snprintf(t.memo, MEMO_LEN, "%s", gtk_entry_get_text(GTK_ENTRY(tx_memo)));

    ledger_reload(&L);
    for (int i = 0; i < L.ntx; i++) {
        const Transaction *o = &L.txs[i];
        if (!strcmp(o->date, sel_tx.date) && !strcmp(o->category, sel_tx.category) && !strcmp(o->memo, sel_tx.memo) &&
            o->amount == sel_tx.amount && o->is_income == sel_tx.is_income) {
            ledger_del_tx(&L, i);  /* 원래 내역 지우기 */
            ledger_add_tx(&L, &t); /* 고친 내용 추가 (날짜 순서 유지) */
            save_ledger();
            char b1[32];
            set_status("수정했어요: %s %s %s원", t.date, t.category, won(t.amount, b1, sizeof b1));
            gtk_entry_set_text(GTK_ENTRY(tx_amount), "");
            gtk_entry_set_text(GTK_ENTRY(tx_memo), "");
            refresh_all();
            return;
        }
    }
    error_dialog("선택한 내역을 찾을 수 없어요. 목록에서 다시 선택해 주세요.");
}

static GtkWidget *build_transactions(void)
{
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_container_set_border_width(GTK_CONTAINER(box), 12);

    GtkWidget *f = gtk_frame_new(" 새 거래 입력 ");
    GtkWidget *g = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(g), 6);
    gtk_grid_set_column_spacing(GTK_GRID(g), 8);
    gtk_container_set_border_width(GTK_CONTAINER(g), 10);

    tx_date = labeled(g, 0, "날짜", gtk_entry_new());
    gtk_entry_set_text(GTK_ENTRY(tx_date), today);
    tx_kind = labeled(g, 1, "구분", gtk_combo_box_text_new());
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(tx_kind), "지출");
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(tx_kind), "수입");
    gtk_combo_box_set_active(GTK_COMBO_BOX(tx_kind), 0);
    tx_cat = labeled(g, 2, "카테고리", gtk_combo_box_text_new());
    tx_amount = labeled(g, 3, "금액(원)", gtk_entry_new());
    gtk_entry_set_placeholder_text(GTK_ENTRY(tx_amount), "예) 8500");
    tx_memo = labeled(g, 4, "메모", gtk_entry_new());
    gtk_entry_set_placeholder_text(GTK_ENTRY(tx_memo), "예) 학식 점심 (띄어쓰기 가능)");
    GtkWidget *save = gtk_button_new_with_label("💾 저장");
    gtk_style_context_add_class(gtk_widget_get_style_context(save), "suggested-action");
    gtk_grid_attach(GTK_GRID(g), save, 1, 5, 1, 1);
    g_signal_connect(save, "clicked", G_CALLBACK(on_tx_save), NULL);
    g_signal_connect(tx_amount, "activate", G_CALLBACK(on_tx_save), NULL);
    g_signal_connect(tx_kind, "changed", G_CALLBACK(on_kind_changed), NULL);
    gtk_container_add(GTK_CONTAINER(f), g);
    gtk_box_pack_start(GTK_BOX(box), f, FALSE, FALSE, 0);

    GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    tx_filter = gtk_combo_box_text_new(); /* 기간: 목록은 fill_month_filter() 가 채움 */
    g_signal_connect(tx_filter, "changed", G_CALLBACK(on_filter_changed), NULL);
    tx_kind_filter = gtk_combo_box_text_new();
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(tx_kind_filter), "수입+지출");
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(tx_kind_filter), "수입만");
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(tx_kind_filter), "지출만");
    gtk_combo_box_set_active(GTK_COMBO_BOX(tx_kind_filter), 0);
    g_signal_connect(tx_kind_filter, "changed", G_CALLBACK(on_filter_changed), NULL);
    GtkWidget *del = gtk_button_new_with_label("🗑 선택 삭제");
    g_signal_connect(del, "clicked", G_CALLBACK(on_tx_delete), NULL);
    gtk_box_pack_start(GTK_BOX(bar), gtk_label_new("내역 보기:"), FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(bar), tx_filter, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(bar), tx_kind_filter, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(bar), gtk_label_new("(열 제목을 누르면 정렬)"), FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(bar), del, FALSE, FALSE, 0);
    GtkWidget *edit = gtk_button_new_with_label("✏️ 선택 수정");
    g_signal_connect(edit, "clicked", G_CALLBACK(on_tx_edit), NULL);
    gtk_box_pack_end(GTK_BOX(bar), edit, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), bar, FALSE, FALSE, 0);

    tx_store = gtk_list_store_new(TX_NCOL, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING,
                                  G_TYPE_INT64);
    tx_view = gtk_tree_view_new_with_model(GTK_TREE_MODEL(tx_store));
    add_text_column(tx_view, "날짜", TX_DATE, TX_DATE, FALSE);
    g_signal_connect(gtk_tree_view_get_selection(GTK_TREE_VIEW(tx_view)), "changed", G_CALLBACK(on_tx_selected), NULL);
    add_text_column(tx_view, "구분", TX_KIND, TX_KIND, FALSE);
    add_text_column(tx_view, "카테고리", TX_CAT, TX_CAT, FALSE);
    add_text_column(tx_view, "금액", TX_AMOUNT_TEXT, TX_AMOUNT, TRUE);
    add_text_column(tx_view, "메모", TX_MEMO, TX_MEMO, FALSE);
    gtk_box_pack_start(GTK_BOX(box), scrolled(tx_view), TRUE, TRUE, 0);
    tx_sum_label = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(tx_sum_label), 0);
    gtk_box_pack_start(GTK_BOX(box), tx_sum_label, FALSE, FALSE, 0);
    return box;
}

/* ============ 카테고리 설정 ============ */

static void on_cat_type_changed(GtkComboBox *c, gpointer u)
{
    (void)u;
    gtk_widget_set_sensitive(cat_day, gtk_combo_box_get_active(c) == CAT_FIXED);
}

static void refresh_categories(void)
{
    char b[32];
    gtk_list_store_clear(cat_store);
    for (int i = 0; i < L.ncat; i++) {
        const Category *c = &L.cats[i];
        char day[16] = "-";
        if (c->type == CAT_FIXED) snprintf(day, sizeof day, "매달 %d일", c->day);
        GtkTreeIter it;
        gtk_list_store_append(cat_store, &it);
        gtk_list_store_set(cat_store, &it, C_NAME, c->name, C_TYPE, cat_type_name(c->type), C_BUDGET_TEXT,
                           won(c->budget, b, sizeof b), C_DAY, day, C_BUDGET, (gint64)c->budget, -1);
    }
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(set_warn), L.set.warn);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(set_danger), L.set.danger);
    char r[32];
    snprintf(r, sizeof r, "%ld", L.set.reserve_init);
    gtk_entry_set_text(GTK_ENTRY(set_reserve), r);
}

static void on_cat_selected(GtkTreeSelection *sel, gpointer u)
{
    (void)u;
    GtkTreeModel *model;
    GtkTreeIter it;
    if (!gtk_tree_selection_get_selected(sel, &model, &it)) return;
    gchar *name;
    gtk_tree_model_get(model, &it, C_NAME, &name, -1);
    int i = ledger_find_cat(&L, name);
    if (i >= 0) {
        const Category *c = &L.cats[i];
        char b[32];
        snprintf(sel_cat, sizeof sel_cat, "%s", c->name);
        gtk_entry_set_text(GTK_ENTRY(cat_name), c->name);
        gtk_combo_box_set_active(GTK_COMBO_BOX(cat_type), c->type);
        snprintf(b, sizeof b, "%ld", c->budget);
        gtk_entry_set_text(GTK_ENTRY(cat_budget), b);
        gtk_spin_button_set_value(GTK_SPIN_BUTTON(cat_day), c->day > 0 ? c->day : 1);
    }
    g_free(name);
}

static void on_cat_save(GtkButton *b, gpointer u)
{
    (void)b;
    (void)u;
    Category c = {0};
    snprintf(c.name, NAME_LEN, "%s", gtk_entry_get_text(GTK_ENTRY(cat_name)));
    g_strstrip(c.name);
    if (c.name[0] == '\0') { error_dialog("카테고리 이름을 입력해 주세요."); return; }
    c.type = (CatType)gtk_combo_box_get_active(GTK_COMBO_BOX(cat_type));
    c.budget = parse_money(gtk_entry_get_text(GTK_ENTRY(cat_budget)));
    if (c.budget < 0) { error_dialog("예산은 숫자로 입력해 주세요."); return; }
    c.day = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(cat_day));

    ledger_reload(&L);
    gboolean exists = ledger_find_cat(&L, c.name) >= 0;
    ledger_set_cat(&L, &c);
    int added = ledger_apply_fixed(&L, today); /* 결제일이 이미 지난 고정지출이면 바로 반영 */
    save_ledger();
    set_status("카테고리 %s: %s%s", exists ? "수정" : "추가", c.name, added ? " (고정지출 자동 등록됨)" : "");
    refresh_all();
}

static void on_cat_delete(GtkButton *b, gpointer u)
{
    (void)b;
    (void)u;
    const char *name = gtk_entry_get_text(GTK_ENTRY(cat_name));
    if (ledger_find_cat(&L, name) < 0) { error_dialog("목록에서 삭제할 카테고리를 선택해 주세요."); return; }
    char q[200];
    snprintf(q, sizeof q, "'%s' 카테고리를 삭제할까요?\n(이미 기록된 내역은 지워지지 않아요)", name);
    if (!confirm_dialog(q)) return;
    char copy[NAME_LEN];
    snprintf(copy, sizeof copy, "%s", name);
    ledger_reload(&L);
    ledger_del_cat(&L, copy);
    save_ledger();
    gtk_entry_set_text(GTK_ENTRY(cat_name), "");
    set_status("카테고리 삭제: %s", copy);
    refresh_all();
}

static void on_settings_save(GtkButton *b, gpointer u)
{
    (void)b;
    (void)u;
    int w = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(set_warn));
    int d = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(set_danger));
    long r = parse_money(gtk_entry_get_text(GTK_ENTRY(set_reserve)));
    if (d <= w) { error_dialog("'위험' 기준은 '주의' 기준보다 커야 해요."); return; }
    if (r < 0) { error_dialog("비상금 시작 금액은 숫자로 입력해 주세요."); return; }
    ledger_reload(&L);
    L.set.warn = w;
    L.set.danger = d;
    L.set.reserve_init = r;
    save_ledger();
    set_status("경고 기준 저장: 주의 %d%%p, 위험 %d%%p", w, d);
    refresh_all();
}

static GtkWidget *build_categories(void)
{
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_container_set_border_width(GTK_CONTAINER(box), 12);

    cat_store = gtk_list_store_new(C_NCOL, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_INT64);
    cat_view = gtk_tree_view_new_with_model(GTK_TREE_MODEL(cat_store));
    add_text_column(cat_view, "이름", C_NAME, C_NAME, FALSE);
    add_text_column(cat_view, "유형", C_TYPE, C_TYPE, FALSE);
    add_text_column(cat_view, "월 예산 / 적립액", C_BUDGET_TEXT, C_BUDGET, TRUE);
    add_text_column(cat_view, "결제일", C_DAY, -1, FALSE);
    g_signal_connect(gtk_tree_view_get_selection(GTK_TREE_VIEW(cat_view)), "changed", G_CALLBACK(on_cat_selected), NULL);
    GtkWidget *left = scrolled(cat_view);
    gtk_widget_set_hexpand(left, TRUE);
    gtk_box_pack_start(GTK_BOX(box), left, TRUE, TRUE, 0);

    GtkWidget *right = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_set_size_request(right, 340, -1);
    gtk_widget_set_hexpand(right, FALSE); /* 안쪽 입력칸의 hexpand 가 위로 전파되어 오른쪽이 넓어지는 것 방지 */

    GtkWidget *f = gtk_frame_new(" 카테고리 추가 / 수정 ");
    GtkWidget *g = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(g), 6);
    gtk_grid_set_column_spacing(GTK_GRID(g), 8);
    gtk_container_set_border_width(GTK_CONTAINER(g), 10);
    cat_name = labeled(g, 0, "이름", gtk_entry_new());
    cat_type = labeled(g, 1, "유형", gtk_combo_box_text_new());
    for (int i = 0; i < 4; i++) gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(cat_type), cat_type_name((CatType)i));
    gtk_combo_box_set_active(GTK_COMBO_BOX(cat_type), CAT_VARIABLE);
    cat_budget = labeled(g, 2, "월 예산(원)", gtk_entry_new());
    cat_day = labeled(g, 3, "결제일", gtk_spin_button_new_with_range(1, 31, 1));
    gtk_widget_set_sensitive(cat_day, FALSE);
    g_signal_connect(cat_type, "changed", G_CALLBACK(on_cat_type_changed), NULL);
    GtkWidget *btns = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget *save = gtk_button_new_with_label("추가 / 수정");
    gtk_style_context_add_class(gtk_widget_get_style_context(save), "suggested-action");
    GtkWidget *del = gtk_button_new_with_label("삭제");
    gtk_style_context_add_class(gtk_widget_get_style_context(del), "destructive-action");
    g_signal_connect(save, "clicked", G_CALLBACK(on_cat_save), NULL);
    g_signal_connect(del, "clicked", G_CALLBACK(on_cat_delete), NULL);
    gtk_box_pack_start(GTK_BOX(btns), save, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(btns), del, TRUE, TRUE, 0);
    gtk_grid_attach(GTK_GRID(g), btns, 1, 4, 1, 1);
    gtk_container_add(GTK_CONTAINER(f), g);
    gtk_box_pack_start(GTK_BOX(right), f, FALSE, FALSE, 0);

    GtkWidget *help = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(help),
                         "<b>고정</b>  결제일에 정해진 금액 (자동 등록)\n"
                         "<b>변동</b>  소비 속도로 월말을 예측\n"
                         "<b>비정기</b>  예측하지 않고 매달 비상금으로 적립\n"
                         "<b>수입</b>  용돈, 아르바이트 등");
    gtk_label_set_xalign(GTK_LABEL(help), 0);
    gtk_widget_set_margin_start(help, 6);
    gtk_box_pack_start(GTK_BOX(right), help, FALSE, FALSE, 0);

    GtkWidget *sf = gtk_frame_new(" 경고 기준 (내 소비 패턴에 맞게) ");
    GtkWidget *sg = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(sg), 6);
    gtk_grid_set_column_spacing(GTK_GRID(sg), 8);
    gtk_container_set_border_width(GTK_CONTAINER(sg), 10);
    set_warn = labeled(sg, 0, "주의 (%p 초과)", gtk_spin_button_new_with_range(0, 100, 1));
    set_danger = labeled(sg, 1, "위험 (%p 초과)", gtk_spin_button_new_with_range(1, 100, 1));
    set_reserve = labeled(sg, 2, "비상금 시작 금액", gtk_entry_new());
    GtkWidget *ssave = gtk_button_new_with_label("기준 저장");
    g_signal_connect(ssave, "clicked", G_CALLBACK(on_settings_save), NULL);
    gtk_grid_attach(GTK_GRID(sg), ssave, 1, 3, 1, 1);
    GtkWidget *note = gtk_label_new("예산 사용률이 이번 달 경과율보다\n몇 %p 높을 때 경고할지 정해요.");
    gtk_style_context_add_class(gtk_widget_get_style_context(note), "dim-label");
    gtk_label_set_xalign(GTK_LABEL(note), 0);
    gtk_grid_attach(GTK_GRID(sg), note, 0, 4, 2, 1);
    gtk_container_add(GTK_CONTAINER(sf), sg);
    gtk_box_pack_start(GTK_BOX(right), sf, FALSE, FALSE, 0);

    gtk_box_pack_start(GTK_BOX(box), right, FALSE, FALSE, 0);
    return box;
}

/* ============ 비상금 ============ */

static void refresh_reserve(const Analysis *A)
{
    char b1[32], b2[32], b3[32], b4[32], b5[32], b6[32], b7[32], m[1024];
    snprintf(m, sizeof m,
             "지난달까지 모은 비상금   <b>%s원</b>\n"
             "이번 달 적립 (목표)        <b>+%s원</b>\n"
             "이번 달 사용                  <b>-%s원</b>\n"
             "<span size='large'>현재 비상금 잔액          <b>%s원</b></span>\n\n"
             "변동지출 예상 %s원 / 변동 예산 %s원 → 예상 초과 <b>%s원</b>\n"
             "초과한 만큼 이번 달 적립에서 빠져요.",
             won(A->reserve_prev, b1, sizeof b1), won(A->irr_alloc, b2, sizeof b2), won(A->irr_spent, b3, sizeof b3),
             won(A->reserve_now, b4, sizeof b4), won(A->var_pred, b5, sizeof b5), won(A->var_budget, b6, sizeof b6),
             won(A->pred_overspend, b7, sizeof b7));
    gtk_label_set_markup(GTK_LABEL(res_summary), m);

    gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(res_bar), A->saving_rate / 100.0);
    snprintf(m, sizeof m, "예상 적립 달성률 %.0f%%", A->saving_rate);
    gtk_progress_bar_set_text(GTK_PROGRESS_BAR(res_bar), m);

    GString *u = g_string_new(NULL);
    for (int i = 0; i < L.ntx; i++) {
        const Transaction *t = &L.txs[i];
        int ci = ledger_find_cat(&L, t->category);
        if (t->is_income || ci < 0 || L.cats[ci].type != CAT_IRREGULAR || strncmp(t->date, A->month, 7) != 0) continue;
        g_string_append_printf(u, "• %s  %s  %s원  %s\n", t->date, t->category, won(t->amount, b1, sizeof b1), t->memo);
    }
    if (u->len == 0) g_string_append(u, "이번 달 비정기 지출이 없어요.");
    gtk_label_set_text(GTK_LABEL(res_uses), u->str);
    g_string_free(u, TRUE);

    gtk_list_store_clear(res_store);
    for (int i = L.nres - 1; i >= 0; i--) {
        const ReserveRecord *r = &L.res[i];
        GtkTreeIter it;
        gtk_list_store_append(res_store, &it);
        gtk_list_store_set(res_store, &it, R_MONTH, r->month, R_ALLOC, won(r->allocated, b1, sizeof b1), R_SAVED,
                           won(r->saved, b2, sizeof b2), R_USED, won(r->used, b3, sizeof b3), R_BALANCE,
                           won(r->balance, b4, sizeof b4), -1);
    }
}

static GtkWidget *build_reserve(void)
{
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_container_set_border_width(GTK_CONTAINER(box), 12);

    GtkWidget *f = gtk_frame_new(" 이번 달 비상금 (옷·경조사·경험처럼 예측할 수 없는 지출) ");
    GtkWidget *inner = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_container_set_border_width(GTK_CONTAINER(inner), 10);
    res_summary = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(res_summary), 0);
    res_bar = gtk_progress_bar_new();
    gtk_progress_bar_set_show_text(GTK_PROGRESS_BAR(res_bar), TRUE);
    gtk_style_context_add_class(gtk_widget_get_style_context(res_bar), "reserve");
    gtk_box_pack_start(GTK_BOX(inner), res_summary, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(inner), res_bar, FALSE, FALSE, 0);
    gtk_container_add(GTK_CONTAINER(f), inner);
    gtk_box_pack_start(GTK_BOX(box), f, FALSE, FALSE, 0);

    GtkWidget *uf = gtk_frame_new(" 이번 달 비상금 사용 내역 ");
    res_uses = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(res_uses), 0);
    gtk_widget_set_margin_start(res_uses, 10);
    gtk_widget_set_margin_top(res_uses, 6);
    gtk_widget_set_margin_bottom(res_uses, 6);
    gtk_container_add(GTK_CONTAINER(uf), res_uses);
    gtk_box_pack_start(GTK_BOX(box), uf, FALSE, FALSE, 0);

    GtkWidget *hf = gtk_frame_new(" 월별 적립 기록 (reserve.txt) ");
    res_store = gtk_list_store_new(R_NCOL, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING);
    GtkWidget *v = gtk_tree_view_new_with_model(GTK_TREE_MODEL(res_store));
    add_text_column(v, "월", R_MONTH, -1, FALSE);
    add_text_column(v, "목표 적립", R_ALLOC, -1, TRUE);
    add_text_column(v, "실제 적립", R_SAVED, -1, TRUE);
    add_text_column(v, "사용", R_USED, -1, TRUE);
    add_text_column(v, "월말 잔액", R_BALANCE, -1, TRUE);
    gtk_container_add(GTK_CONTAINER(hf), scrolled(v));
    gtk_box_pack_start(GTK_BOX(box), hf, TRUE, TRUE, 0);
    return box;
}

/* ============ 리포트 ============ */

static void refresh_report(void)
{
    char *mem = NULL;
    size_t len = 0;
    FILE *fp = open_memstream(&mem, &len);
    if (!fp) return;
    write_report(&L, today, fp);
    fclose(fp);
    gtk_text_buffer_set_text(report_buf, mem, (int)len);
    free(mem);
}

static void on_report_child_done(GPid pid, gint status, gpointer data)
{
    char *path = data;
    if (g_spawn_check_wait_status(status, NULL))
        set_status("리포트 저장 완료 (자식 프로세스 PID %d): %s", (int)pid, path);
    else
        set_status("리포트 저장 실패 (PID %d)", (int)pid);
    g_spawn_close_pid(pid);
    g_free(path);
}

static void on_report_save(GtkButton *b, gpointer u)
{
    (void)b;
    (void)u;
    char path[700];
    int pid = save_report_fork(&L, today, path, sizeof path);
    if (pid < 0) { error_dialog("리포트를 저장하지 못했어요."); return; }
    set_status("자식 프로세스(PID %d)가 리포트를 작성하는 중...", pid);
    g_child_watch_add((GPid)pid, on_report_child_done, g_strdup(path)); /* 끝나면 알림 받기 */
}

static void on_report_refresh(GtkButton *b, gpointer u)
{
    (void)b;
    (void)u;
    refresh_all();
    set_status("리포트를 새로 만들었어요.");
}

static GtkWidget *build_report(void)
{
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_container_set_border_width(GTK_CONTAINER(box), 12);
    GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *r = gtk_button_new_with_label("🔄 새로고침");
    GtkWidget *s = gtk_button_new_with_label("📄 파일로 저장 (fork)");
    g_signal_connect(r, "clicked", G_CALLBACK(on_report_refresh), NULL);
    g_signal_connect(s, "clicked", G_CALLBACK(on_report_save), NULL);
    gtk_box_pack_start(GTK_BOX(bar), r, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(bar), s, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), bar, FALSE, FALSE, 0);

    GtkWidget *tv = gtk_text_view_new();
    gtk_text_view_set_editable(GTK_TEXT_VIEW(tv), FALSE);
    gtk_text_view_set_monospace(GTK_TEXT_VIEW(tv), TRUE);
    gtk_text_view_set_left_margin(GTK_TEXT_VIEW(tv), 8);
    report_buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(tv));
    gtk_box_pack_start(GTK_BOX(box), scrolled(tv), TRUE, TRUE, 0);
    return box;
}

/* ============ 전체 ============ */

static void refresh_all(void)
{
    Analysis A;
    ledger_reload(&L);
    analyze(&L, today, &A);
    refresh_dashboard(&A);
    refresh_reserve(&A);
    analysis_free(&A);
    fill_tx_categories();
    fill_month_filter();
    refresh_tx_list();
    refresh_categories();
    refresh_report();
}

static void load_css(void)
{
    const char *css =
        ".card { background: alpha(@theme_fg_color, 0.05); border-radius: 10px; padding: 12px 14px; }"
        ".card-title { opacity: 0.7; }"
        ".warn { font-size: 105%; }"
        "progressbar trough { min-height: 16px; }"
        "progressbar progress { min-height: 16px; }"
        "progressbar.safe progress { background-color: #2e9e5b; border-color: #2e9e5b; }"
        "progressbar.caution progress { background-color: #e0a100; border-color: #e0a100; }"
        "progressbar.danger progress { background-color: #e0562b; border-color: #e0562b; }"
        "progressbar.over progress { background-color: #b0182b; border-color: #b0182b; }"
        "progressbar.neutral progress { background-color: #6c7a89; border-color: #6c7a89; }"
        "progressbar.reserve progress { background-color: #3b7dd8; border-color: #3b7dd8; }"
        ".statusbar { padding: 4px 10px; opacity: 0.85; }";
    GtkCssProvider *p = gtk_css_provider_new();
    gtk_css_provider_load_from_data(p, css, -1, NULL);
    gtk_style_context_add_provider_for_screen(gdk_screen_get_default(), GTK_STYLE_PROVIDER(p),
                                              GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(p);
}

/* ---- 보고서용 화면 캡처: CM_SCREENSHOT=폴더 로 실행하면 탭마다 PNG 저장 후 종료 ---- */
static int shot_page = 0;
static gboolean take_shot(gpointer dir)
{
    GdkWindow *gw = gtk_widget_get_window(win);
    if (gw) {
        int w = gdk_window_get_width(gw), h = gdk_window_get_height(gw);
        GdkPixbuf *pb = gdk_pixbuf_get_from_window(gw, 0, 0, w, h);
        if (pb) {
            char path[600];
            snprintf(path, sizeof path, "%s/tab%d.png", (char *)dir, shot_page + 1);
            gdk_pixbuf_save(pb, path, "png", NULL, NULL);
            g_object_unref(pb);
        }
    }
    if (++shot_page >= gtk_notebook_get_n_pages(GTK_NOTEBOOK(notebook))) {
        gtk_main_quit();
        return G_SOURCE_REMOVE;
    }
    gtk_notebook_set_current_page(GTK_NOTEBOOK(notebook), shot_page);
    return G_SOURCE_CONTINUE;
}

int main(int argc, char **argv)
{
    char dir[512];
    gtk_init(&argc, &argv);
    cm_today(today);
    cm_default_dir(dir, sizeof dir);
    int changed = ledger_startup(&L, dir, today);
    if (changed < 0) {
        fprintf(stderr, "데이터 폴더를 열 수 없어요: %s\n", dir);
        return 1;
    }
    load_css();

    win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_default_size(GTK_WINDOW(win), 980, 700);
    g_signal_connect(win, "destroy", G_CALLBACK(gtk_main_quit), NULL);

    GtkWidget *hb = gtk_header_bar_new();
    gtk_header_bar_set_show_close_button(GTK_HEADER_BAR(hb), TRUE);
    gtk_header_bar_set_title(GTK_HEADER_BAR(hb), "가계부");
    char sub[64];
    snprintf(sub, sizeof sub, "대학생 지출 관리 · 기준일 %s", today);
    gtk_header_bar_set_subtitle(GTK_HEADER_BAR(hb), sub);
    gtk_window_set_titlebar(GTK_WINDOW(win), hb);

    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    notebook = gtk_notebook_new();
    gtk_notebook_append_page(GTK_NOTEBOOK(notebook), build_dashboard(), gtk_label_new("📊 대시보드"));
    gtk_notebook_append_page(GTK_NOTEBOOK(notebook), build_transactions(), gtk_label_new("✏️ 수입·지출"));
    gtk_notebook_append_page(GTK_NOTEBOOK(notebook), build_categories(), gtk_label_new("🗂 카테고리 설정"));
    gtk_notebook_append_page(GTK_NOTEBOOK(notebook), build_reserve(), gtk_label_new("💰 비상금"));
    gtk_notebook_append_page(GTK_NOTEBOOK(notebook), build_report(), gtk_label_new("📄 리포트"));
    gtk_box_pack_start(GTK_BOX(vbox), notebook, TRUE, TRUE, 0);

    statusbar_label = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(statusbar_label), 0);
    gtk_style_context_add_class(gtk_widget_get_style_context(statusbar_label), "statusbar");
    gtk_box_pack_start(GTK_BOX(vbox), statusbar_label, FALSE, FALSE, 0);
    gtk_container_add(GTK_CONTAINER(win), vbox);

    refresh_all();
    if (changed > 0) set_status("고정지출 자동 등록 / 비상금 정산 %d건을 처리했어요. 데이터: %s", changed, dir);
    else set_status("데이터 폴더: %s", dir);

    gtk_widget_show_all(win);

    const char *shot = getenv("CM_SCREENSHOT");
    if (shot && *shot) g_timeout_add(1200, take_shot, (gpointer)shot);

    gtk_main();
    ledger_free(&L);
    return 0;
}
