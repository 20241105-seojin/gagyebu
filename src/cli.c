/*
 * 가계부 - 터미널 프로그램 (main)
 *
 * 참고 코드(expense_tracker.c)의 메뉴 방식을 이어받아 기능을 확장했다.
 *
 * 사용법:
 *   ./gagyebu               메뉴 실행
 *   ./gagyebu status        이번 달 현황·경고 출력
 *   ./gagyebu reserve       비상금 현황 출력
 *   ./gagyebu report        월별 리포트를 표준출력으로 (리다이렉션 가능)
 *   ./gagyebu save-report   fork() 로 자식 프로세스가 reports/ 에 리포트 저장
 *   ./gagyebu auto          고정지출 자동 등록 + 지난달 비상금 정산 (cron 용)
 */
#define _POSIX_C_SOURCE 200809L
#include "core.h"

#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static Ledger L;
static char today[DATE_LEN];
static int use_color = 0;

/* ---------- 출력 꾸미기 (터미널일 때만 색상 사용) ---------- */

#define C_RESET (use_color ? "\033[0m" : "")
#define C_BOLD (use_color ? "\033[1m" : "")
#define C_DIM (use_color ? "\033[2m" : "")
#define C_RED (use_color ? "\033[31m" : "")
#define C_GREEN (use_color ? "\033[32m" : "")
#define C_YELLOW (use_color ? "\033[33m" : "")
#define C_BLUE (use_color ? "\033[34m" : "")
#define C_CYAN (use_color ? "\033[36m" : "")

static const char *status_color(Status s)
{
    switch (s) {
    case ST_SAFE: return C_GREEN;
    case ST_CAUTION: return C_YELLOW;
    case ST_DANGER:
    case ST_OVER: return C_RED;
    default: return C_BLUE;
    }
}

/* 10칸 막대: [████████░░] */
static const char *bar(double frac, char *out, size_t n)
{
    int cells = (int)(frac * 10 + 0.5);
    if (cells < 0) cells = 0;
    if (cells > 10) cells = 10;
    size_t j = 0;
    out[j++] = '[';
    for (int i = 0; i < 10 && j + 4 < n; i++) {
        const char *c = i < cells ? "█" : "░";
        memcpy(out + j, c, strlen(c));
        j += strlen(c);
    }
    out[j++] = ']';
    out[j] = '\0';
    return out;
}

static void title(const char *t)
{
    printf("\n%s━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━%s\n", C_CYAN, C_RESET);
    printf(" %s%s%s\n", C_BOLD, t, C_RESET);
    printf("%s━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━%s\n", C_CYAN, C_RESET);
}

/* ---------- 입력 ---------- */

#define INPUT_EOF (-999)

/* 기존 코드의 scanf("%s") 는 띄어쓰기가 들어가면 입력이 깨져서 fgets 로 한 줄씩 받는다 */
static int read_line(const char *prompt, char *buf, size_t n)
{
    printf("%s", prompt);
    fflush(stdout);
    if (!fgets(buf, (int)n, stdin)) return 0;
    buf[strcspn(buf, "\r\n")] = '\0';
    return 1;
}

/* 숫자 입력. 쉼표는 무시 (12,500 도 가능). 빈 입력은 -1, 입력 끝은 INPUT_EOF */
static long read_long(const char *prompt)
{
    char buf[64];
    if (!read_line(prompt, buf, sizeof buf)) return INPUT_EOF;
    long v = 0;
    int any = 0;
    for (char *p = buf; *p; p++) {
        if (*p >= '0' && *p <= '9') { v = v * 10 + (*p - '0'); any = 1; }
        else if (*p != ',' && *p != ' ') return -1;
    }
    return any ? v : -1;
}

static void pause_enter(void)
{
    char buf[8];
    read_line("\n(엔터를 누르면 메뉴로)", buf, sizeof buf);
}

static void save_or_warn(void)
{
    if (ledger_save(&L) != 0) printf("⚠️  저장에 실패했어요 (%s)\n", L.dir);
}

/* ---------- 현황 ---------- */

static void print_status(void)
{
    Analysis A;
    char b1[32], b2[32], b3[32], bb[64], t[128];
    analyze(&L, today, &A);

    snprintf(t, sizeof t, "가계부 · %s 현황  (%d/%d일, 경과율 %.1f%%)", A.month, A.day, A.days_in_month,
             A.elapsed);
    title(t);

    printf(" 이번 달 잔액     %s%12s원%s  (수입 %s / 지출 %s)\n", C_BOLD, won(A.balance, b1, sizeof b1), C_RESET,
           won(A.income, b2, sizeof b2), won(A.expense, b3, sizeof b3));
    int over = A.month_end_pred > A.total_budget;
    printf(" 월말 예상 지출   %s%s%12s원%s  / 예산 %s원 %s\n", C_BOLD, over ? C_RED : C_GREEN,
           won(A.month_end_pred, b1, sizeof b1), C_RESET, won(A.total_budget, b2, sizeof b2),
           over ? "⚠️  초과 예상" : "✅");
    printf(" 하루 권장 지출   %s%12s원%s  (현재 하루 평균 %s원, 남은 %d일)\n", C_BOLD,
           won(A.daily_recommend, b1, sizeof b1), C_RESET, won(A.daily_avg, b2, sizeof b2), A.remaining_days);
    printf(" 비상금 잔액      %s%12s원%s  (예상 적립 달성률 %.0f%%)\n", C_BOLD, won(A.reserve_now, b1, sizeof b1), C_RESET,
           A.saving_rate);

    printf("\n %s[카테고리별 상태]%s 예산 사용률 vs 이번 달 경과율 %.1f%%\n", C_BOLD, C_RESET, A.elapsed);
    for (int i = 0; i < A.nstats; i++) {
        const CatStat *s = &A.stats[i];
        double frac = s->cat->budget > 0 ? (double)s->spent / s->cat->budget : 0;
        const char *icon, *color, *tail = "";
        char tailbuf[64] = "";
        if (s->cat->type == CAT_VARIABLE) {
            icon = status_icon(s->status);
            color = status_color(s->status);
            snprintf(tailbuf, sizeof tailbuf, " %s", status_name(s->status));
            tail = tailbuf;
        } else if (s->cat->type == CAT_FIXED) {
            icon = s->paid ? "✅" : "📅";
            color = C_DIM;
            if (s->paid) tail = " 결제완료";
            else { snprintf(tailbuf, sizeof tailbuf, " %d일 결제 예정", s->cat->day); tail = tailbuf; }
        } else {
            icon = "💰";
            color = C_BLUE;
            tail = " 비상금에서 사용";
        }
        printf("  %s %s%s%s %3.0f%%  %s [%s]  %s / %s원%s%s%s\n", icon, color, bar(frac, bb, sizeof bb), C_RESET,
               s->usage, s->cat->name, cat_type_name(s->cat->type), won(s->spent, b1, sizeof b1),
               won(s->cat->budget, b2, sizeof b2), color, tail, C_RESET);
    }

    printf("\n %s[경고·상황 판단]%s\n", C_BOLD, C_RESET);
    if (A.nwarn == 0) printf("  ✅ 경고 없음 — 잘 관리하고 있어요!\n");
    for (int i = 0; i < A.nwarn; i++) printf("  %s\n", A.warnings[i]);
    analysis_free(&A);
}

static void print_reserve(void)
{
    Analysis A;
    char b1[32], b2[32], bb[64];
    analyze(&L, today, &A);

    title("비상금 현황 — 옷·경조사·경험처럼 예측할 수 없는 지출");
    printf(" 지난달까지 모은 비상금   %12s원\n", won(A.reserve_prev, b1, sizeof b1));
    printf(" 이번 달 적립 (목표)     +%12s원\n", won(A.irr_alloc, b1, sizeof b1));
    printf(" 이번 달 사용            -%12s원\n", won(A.irr_spent, b1, sizeof b1));
    printf(" ─────────────────────────────────────\n");
    printf(" %s현재 비상금 잔액         %12s원%s\n", C_BOLD, won(A.reserve_now, b1, sizeof b1), C_RESET);

    const char *col = A.saving_rate >= 100 ? C_GREEN : (A.saving_rate >= 70 ? C_YELLOW : C_RED);
    printf("\n 예상 적립 달성률  %s%s%s %.0f%%\n", col, bar(A.saving_rate / 100.0, bb, sizeof bb), C_RESET, A.saving_rate);
    printf("   변동지출 예상 %s원 / 변동 예산 %s원", won(A.var_pred, b1, sizeof b1), won(A.var_budget, b2, sizeof b2));
    if (A.pred_overspend > 0) printf(" → 초과 %s원은 이번 달 적립에서 빠져요\n", won(A.pred_overspend, b1, sizeof b1));
    else printf(" → 초과 없음, 목표만큼 적립돼요\n");

    printf("\n %s[이번 달 사용 내역]%s\n", C_BOLD, C_RESET);
    int shown = 0;
    for (int i = 0; i < L.ntx; i++) {
        const Transaction *t = &L.txs[i];
        int ci = ledger_find_cat(&L, t->category);
        if (t->is_income || ci < 0 || L.cats[ci].type != CAT_IRREGULAR || strncmp(t->date, A.month, 7) != 0) continue;
        printf("  - %s  %s  %s원  %s\n", t->date, t->category, won(t->amount, b1, sizeof b1), t->memo);
        shown++;
    }
    if (!shown) printf("  없음\n");

    printf("\n %s[월별 적립 기록]%s (reserve.txt)\n", C_BOLD, C_RESET);
    if (L.nres == 0) printf("  아직 정산된 달이 없어요 (달이 바뀌면 자동 정산)\n");
    for (int i = 0; i < L.nres; i++) {
        const ReserveRecord *r = &L.res[i];
        char a[32], s[32], u[32], b[32];
        printf("  %s  목표 %s / 실제 적립 %s / 사용 %s / 월말 잔액 %s원\n", r->month, won(r->allocated, a, sizeof a),
               won(r->saved, s, sizeof s), won(r->used, u, sizeof u), won(r->balance, b, sizeof b));
    }
    analysis_free(&A);
}

/* ---------- 카테고리 ---------- */

static void list_categories(void)
{
    char b[32];
    printf("\n %s[카테고리]%s\n", C_BOLD, C_RESET);
    for (int i = 0; i < L.ncat; i++) {
        const Category *c = &L.cats[i];
        printf("  %2d. [%s] %s  %s원", i + 1, cat_type_name(c->type), c->name, won(c->budget, b, sizeof b));
        if (c->type == CAT_FIXED) printf("  (매달 %d일)", c->day);
        if (c->type == CAT_IRREGULAR) printf("  (매달 적립)");
        putchar('\n');
    }
}

static void edit_categories(void)
{
    char name[NAME_LEN], type[32];
    ledger_reload(&L);
    title("카테고리 설정 — 내 소비 패턴에 맞게 직접 만들기");
    list_categories();
    printf("\n  유형 설명: 고정(결제일에 자동 등록) / 변동(소비 속도로 예측) /\n"
           "            비정기(예측하지 않고 비상금으로 적립) / 수입\n");
    long k = read_long("\n 1. 추가·수정  2. 삭제  0. 돌아가기 > ");
    if (k == 1) {
        Category c = {0};
        read_line(" 이름 (같은 이름이면 수정) > ", c.name, NAME_LEN);
        read_line(" 유형 (고정/변동/비정기/수입) > ", type, sizeof type);
        int t = cat_type_from_name(type);
        if (t < 0 || c.name[0] == '\0') { printf(" 입력이 올바르지 않아요.\n"); return; }
        c.type = (CatType)t;
        c.budget = read_long(t == CAT_IRREGULAR ? " 월 적립액(원) > " : (t == CAT_INCOME ? " 예상 월 수입(원) > " : " 월 예산(원) > "));
        if (c.budget < 0) c.budget = 0;
        if (t == CAT_FIXED) {
            c.day = (int)read_long(" 결제일 (1~31) > ");
            if (c.day < 1 || c.day > 31) c.day = 1;
        }
        int existed = ledger_find_cat(&L, c.name) >= 0;
        ledger_set_cat(&L, &c);
        if (ledger_apply_fixed(&L, today) > 0) printf(" 결제일이 지난 고정지출이라 이번 달 내역에 자동 등록했어요.\n");
        save_or_warn();
        printf(" ✅ %s했어요: [%s] %s\n", existed ? "수정" : "추가", cat_type_name(c.type), c.name);
    } else if (k == 2) {
        long n = read_long(" 삭제할 번호 > ");
        if (n < 1 || n > L.ncat) { printf(" 없는 번호예요.\n"); return; }
        snprintf(name, sizeof name, "%s", L.cats[n - 1].name);
        ledger_del_cat(&L, name);
        save_or_warn();
        printf(" 🗑  삭제했어요: %s (이미 기록된 내역은 남아 있어요)\n", name);
    }
}

static void edit_settings(void)
{
    char b[32];
    ledger_reload(&L);
    title("경고 기준 설정");
    printf(" 예산 사용률이 이번 달 경과율보다 몇 %%p 높을 때 경고할지 정해요.\n");
    printf(" 현재: 주의 %d%%p 초과 / 위험 %d%%p 초과 / 비상금 시작 금액 %s원\n", L.set.warn, L.set.danger,
           won(L.set.reserve_init, b, sizeof b));
    printf(" (엔터만 누르면 그대로 유지)\n\n");
    long w = read_long(" 주의 기준 (%p) > ");
    long d = read_long(" 위험 기준 (%p) > ");
    long r = read_long(" 비상금 시작 금액 (이미 모아 둔 돈, 원) > ");
    int nw = w >= 0 ? (int)w : L.set.warn, nd = d >= 0 ? (int)d : L.set.danger;
    if (nd <= nw) { printf(" '위험' 기준은 '주의' 기준보다 커야 해요.\n"); return; }
    L.set.warn = nw;
    L.set.danger = nd;
    if (r >= 0) L.set.reserve_init = r;
    save_or_warn();
    printf(" ✅ 저장했어요: 주의 %d%%p / 위험 %d%%p / 비상금 시작 %s원\n", L.set.warn, L.set.danger,
           won(L.set.reserve_init, b, sizeof b));
}

/* ---------- 거래 ---------- */

static void add_transaction(void)
{
    char buf[128], b1[32];
    Transaction t = {0};
    ledger_reload(&L); /* cron 이 그사이 기록했을 수 있으니 다시 읽고 추가 */
    title("수입/지출 추가");
    long k = read_long(" 1. 지출  2. 수입 > ");
    if (k != 1 && k != 2) { printf(" 취소했어요.\n"); return; }
    t.is_income = (k == 2);

    printf("\n");
    int map[256], n = 0;
    for (int i = 0; i < L.ncat && n < 256; i++) {
        if ((L.cats[i].type == CAT_INCOME) != t.is_income) continue;
        map[n++] = i;
        printf("  %2d. %s [%s]\n", n, L.cats[i].name, cat_type_name(L.cats[i].type));
    }
    if (n == 0) { printf(" 먼저 카테고리를 만들어 주세요.\n"); return; }
    long ci = read_long(" 카테고리 번호 > ");
    if (ci < 1 || ci > n) { printf(" 잘못된 번호예요.\n"); return; }
    const Category *c = &L.cats[map[ci - 1]];
    snprintf(t.category, NAME_LEN, "%s", c->name);

    t.amount = read_long(" 금액(원) > ");
    if (t.amount <= 0) { printf(" 금액이 올바르지 않아요.\n"); return; }
    read_line(" 메모 (띄어쓰기 가능) > ", t.memo, MEMO_LEN);
    snprintf(buf, sizeof buf, " 날짜 [엔터 = %s] > ", today);
    read_line(buf, t.date, DATE_LEN);
    if (t.date[0] == '\0') snprintf(t.date, DATE_LEN, "%s", today);
    if (!cm_valid_date(t.date)) { printf(" 날짜 형식은 YYYY-MM-DD 예요.\n"); return; }

    if (c->type == CAT_IRREGULAR) {
        Analysis A;
        analyze(&L, today, &A);
        if (t.amount > A.reserve_now) {
            printf(" %s⚠️  비상금 잔액(%s원)보다 큰 지출이에요!%s\n", C_RED, won(A.reserve_now, b1, sizeof b1), C_RESET);
            read_line(" 그래도 저장할까요? (y/n) > ", buf, sizeof buf);
            if (buf[0] != 'y' && buf[0] != 'Y') { analysis_free(&A); printf(" 취소했어요.\n"); return; }
        } else {
            printf(" 💰 비상금에서 처리돼요. 이번 달 예산 초과 경고에는 포함되지 않아요.\n");
        }
        analysis_free(&A);
    }
    ledger_add_tx(&L, &t);
    save_or_warn();
    printf(" ✅ 저장했어요: %s %s %s %s원\n", t.date, t.is_income ? "수입" : "지출", t.category,
           won(t.amount, b1, sizeof b1));

    /* 저장 직후 해당 카테고리 상태를 바로 보여준다 */
    if (c->type == CAT_VARIABLE) {
        Analysis A;
        analyze(&L, today, &A);
        for (int i = 0; i < A.nstats; i++)
            if (!strcmp(A.stats[i].cat->name, t.category))
                printf(" → %s %s: 예산의 %.0f%% 사용 (%s)\n", status_icon(A.stats[i].status), t.category,
                       A.stats[i].usage, status_name(A.stats[i].status));
        analysis_free(&A);
    }
}

static int list_month(void)
{
    char month[MONTH_LEN], b[32];
    cm_month_of(today, month);
    ledger_reload(&L);
    printf("\n %s[%s 내역]%s\n", C_BOLD, month, C_RESET);
    int shown = 0;
    for (int i = 0; i < L.ntx; i++) {
        const Transaction *t = &L.txs[i];
        if (strncmp(t->date, month, 7) != 0) continue;
        printf("  %3d. %s %s%s%s  %10s원  %s  %s%s%s\n", i + 1, t->date, t->is_income ? C_GREEN : C_RED,
               t->is_income ? "수입" : "지출", C_RESET, won(t->amount, b, sizeof b), t->category, C_DIM, t->memo, C_RESET);
        shown++;
    }
    if (!shown) printf("  기록이 없어요.\n");
    return shown;
}

static void delete_transaction(void)
{
    if (!list_month()) return;
    long n = read_long("\n 삭제할 번호 (엔터 = 취소) > ");
    if (n <= 0) return;
    if (n > L.ntx) { printf(" 없는 번호예요.\n"); return; }
    char b[32];
    Transaction t = L.txs[n - 1];
    ledger_del_tx(&L, (int)n - 1);
    save_or_warn();
    printf(" 🗑  삭제했어요: %s %s %s원\n", t.date, t.category, won(t.amount, b, sizeof b));
}

/* ---------- 리포트 (fork) ---------- */

static int save_report(void)
{
    char path[700];
    int pid = save_report_fork(&L, today, path, sizeof path); /* 자식 프로세스가 파일 작성 */
    if (pid < 0) { printf(" 리포트 저장 실패\n"); return 1; }
    printf(" 자식 프로세스(PID %d)가 리포트를 작성하는 중... (부모 PID %d)\n", pid, (int)getpid());
    int st = 0;
    waitpid(pid, &st, 0); /* 자식이 끝날 때까지 기다림 */
    if (WIFEXITED(st) && WEXITSTATUS(st) == 0) {
        printf(" ✅ 리포트 저장 완료: %s\n", path);
        return 0;
    }
    printf(" 리포트 저장 실패 (종료 코드 %d)\n", WIFEXITED(st) ? WEXITSTATUS(st) : -1);
    return 1;
}

/* ---------- main ---------- */

int main(int argc, char **argv)
{
    char dir[512];
    use_color = isatty(STDOUT_FILENO) && !getenv("NO_COLOR");
    cm_today(today);
    cm_default_dir(dir, sizeof dir);
    int changed = ledger_startup(&L, dir, today);
    if (changed < 0) {
        fprintf(stderr, "데이터 폴더를 열 수 없어요: %s\n", dir);
        return 1;
    }

    if (argc > 1) {
        int rc = 0;
        if (!strcmp(argv[1], "auto")) printf("[%s] 자동 처리 %d건 (고정지출 등록 / 비상금 정산)\n", today, changed);
        else if (!strcmp(argv[1], "status")) print_status();
        else if (!strcmp(argv[1], "reserve")) print_reserve();
        else if (!strcmp(argv[1], "report")) write_report(&L, today, stdout);
        else if (!strcmp(argv[1], "save-report")) rc = save_report();
        else {
            fprintf(stderr, "사용법: %s [status|reserve|report|save-report|auto]\n", argv[0]);
            rc = 2;
        }
        ledger_free(&L);
        return rc;
    }

    if (changed > 0) printf(" 📌 고정지출 자동 등록 / 비상금 정산 %d건을 처리했어요.\n", changed);
    while (1) {
        title("💸 가계부 — 대학생 지출 관리");
        printf(" 기준일 %s   데이터 %s%s%s\n\n", today, C_DIM, L.dir, C_RESET);
        printf("  1. 수입/지출 추가          6. 카테고리 설정\n");
        printf("  2. 이번 달 내역            7. 경고 기준 설정\n");
        printf("  3. 내역 삭제               8. 월별 리포트 보기\n");
        printf("  4. 이번 달 현황·경고       9. 월별 리포트 저장 (fork)\n");
        printf("  5. 비상금 현황             0. 종료\n");
        long c = read_long("\n 선택 > ");
        if (c == INPUT_EOF || c == 0) break;
        ledger_reload(&L);
        switch (c) {
        case 1: add_transaction(); break;
        case 2: list_month(); break;
        case 3: delete_transaction(); break;
        case 4: print_status(); break;
        case 5: print_reserve(); break;
        case 6: edit_categories(); break;
        case 7: edit_settings(); break;
        case 8: write_report(&L, today, stdout); break;
        case 9: save_report(); break;
        default: printf(" 잘못된 선택이에요.\n"); continue;
        }
        pause_enter();
    }
    printf(" 가계부를 종료합니다. 👋\n");
    ledger_free(&L);
    return 0;
}
