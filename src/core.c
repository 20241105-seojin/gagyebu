/*
 * 가계부 - 핵심 로직 구현
 * 참고 코드: https://github.com/artificialsahil/EXPENSE-TRACKER
 */
#define _POSIX_C_SOURCE 200809L
#include "core.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

/* ================= 공통 유틸 ================= */

const char *won(long v, char *buf, size_t n)
{
    char tmp[32];
    int neg = v < 0;
    unsigned long u = neg ? (unsigned long)(-v) : (unsigned long)v;
    snprintf(tmp, sizeof tmp, "%lu", u);
    int len = (int)strlen(tmp), j = 0;
    char out[48];
    if (neg) out[j++] = '-';
    for (int i = 0; i < len; i++) {
        out[j++] = tmp[i];
        int left = len - i - 1;
        if (left > 0 && left % 3 == 0) out[j++] = ',';
    }
    out[j] = '\0';
    snprintf(buf, n, "%s", out);
    return buf;
}

void cm_sanitize(char *s)
{
    for (; *s; s++)
        if (*s == '|' || *s == '\n' || *s == '\r') *s = '/';
}

static void copy_str(char *dst, const char *src, size_t n)
{
    size_t l = src ? strlen(src) : 0;
    if (l >= n) l = n - 1;
    if (l) memcpy(dst, src, l);
    dst[l] = '\0';
}

/* '|' 로 구분된 줄을 나눈다. 빈 칸도 하나의 필드로 센다 (strtok 은 빈 칸을 건너뛰어서 직접 구현) */
static int split_line(char *line, char **f, int maxf)
{
    int n = 0;
    char *p = line;
    f[n++] = p;
    while (*p && n < maxf) {
        if (*p == '|') {
            *p = '\0';
            f[n++] = p + 1;
        }
        p++;
    }
    return n;
}

static void chomp(char *s)
{
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == '\n' || s[n - 1] == '\r')) s[--n] = '\0';
}

/* ================= 날짜 ================= */

int cm_days_in_month(int y, int m)
{
    static const int d[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0)) return 29;
    if (m < 1 || m > 12) return 30;
    return d[m - 1];
}

int cm_parse_date(const char *s, int *y, int *m, int *d)
{
    int a, b, c;
    if (!s || sscanf(s, "%d-%d-%d", &a, &b, &c) != 3) return 0;
    if (a < 1970 || a > 2999 || b < 1 || b > 12 || c < 1 || c > cm_days_in_month(a, b)) return 0;
    if (y) *y = a;
    if (m) *m = b;
    if (d) *d = c;
    return 1;
}

int cm_valid_date(const char *s)
{
    return s && strlen(s) == 10 && cm_parse_date(s, NULL, NULL, NULL);
}

void cm_today(char out[DATE_LEN])
{
    const char *env = getenv("CM_TODAY");
    if (env && cm_valid_date(env)) {
        copy_str(out, env, DATE_LEN);
        return;
    }
    time_t t = time(NULL);
    struct tm tm;
    localtime_r(&t, &tm);
    strftime(out, DATE_LEN, "%Y-%m-%d", &tm);
}

void cm_month_of(const char *date, char out[MONTH_LEN])
{
    snprintf(out, MONTH_LEN, "%.7s", date);
}

void cm_prev_month(const char *month, char out[MONTH_LEN])
{
    int y = 2000, m = 1;
    sscanf(month, "%d-%d", &y, &m);
    if (--m < 1) { m = 12; y--; }
    char tmp[32];
    snprintf(tmp, sizeof tmp, "%04d-%02d", y, m);
    copy_str(out, tmp, MONTH_LEN);
}

void cm_next_month(const char *month, char out[MONTH_LEN])
{
    int y = 2000, m = 1;
    sscanf(month, "%d-%d", &y, &m);
    if (++m > 12) { m = 1; y++; }
    char tmp[32];
    snprintf(tmp, sizeof tmp, "%04d-%02d", y, m);
    copy_str(out, tmp, MONTH_LEN);
}

/* ================= 카테고리 ================= */

static const char *TYPE_NAMES[] = {"고정", "변동", "비정기", "수입"};

const char *cat_type_name(CatType t)
{
    return (t >= 0 && t <= 3) ? TYPE_NAMES[t] : "변동";
}

int cat_type_from_name(const char *s)
{
    for (int i = 0; i < 4; i++)
        if (strcmp(s, TYPE_NAMES[i]) == 0) return i;
    return -1;
}

int ledger_find_cat(const Ledger *L, const char *name)
{
    for (int i = 0; i < L->ncat; i++)
        if (strcmp(L->cats[i].name, name) == 0) return i;
    return -1;
}

int ledger_set_cat(Ledger *L, const Category *c)
{
    Category nc = *c;
    cm_sanitize(nc.name);
    if (nc.name[0] == '\0') return -1;
    if (nc.type != CAT_FIXED) nc.day = 0;
    if (nc.type == CAT_FIXED && (nc.day < 1 || nc.day > 31)) nc.day = 1;
    if (nc.budget < 0) nc.budget = 0;

    int i = ledger_find_cat(L, nc.name);
    if (i >= 0) {
        L->cats[i] = nc;
        return i;
    }
    if (L->ncat == L->capcat) {
        int cap = L->capcat ? L->capcat * 2 : 16;
        Category *p = realloc(L->cats, sizeof(Category) * cap);
        if (!p) return -1;
        L->cats = p;
        L->capcat = cap;
    }
    L->cats[L->ncat] = nc;
    return L->ncat++;
}

int ledger_del_cat(Ledger *L, const char *name)
{
    int i = ledger_find_cat(L, name);
    if (i < 0) return -1;
    memmove(&L->cats[i], &L->cats[i + 1], sizeof(Category) * (L->ncat - i - 1));
    L->ncat--;
    return 0;
}

/* 카테고리 이름 바꾸기: 기존 거래 내역의 카테고리 이름도 함께 바꾼다 */
int ledger_rename_cat(Ledger *L, const char *old_name, const char *new_name)
{
    int i = ledger_find_cat(L, old_name);
    if (i < 0) return -1;                             /* 원래 카테고리가 없음 */
    if (ledger_find_cat(L, new_name) >= 0) return -2; /* 새 이름이 이미 있음 */

    char oldn[NAME_LEN], newn[NAME_LEN];
    copy_str(oldn, old_name, NAME_LEN);
    copy_str(newn, new_name, NAME_LEN);
    cm_sanitize(newn);

    int changed = 0;
    for (int k = 0; k < L->ntx; k++) {
        if (strcmp(L->txs[k].category, oldn) == 0) {
            copy_str(L->txs[k].category, newn, NAME_LEN);
            changed++;
        }
    }
    copy_str(L->cats[i].name, newn, NAME_LEN);
    return changed; /* 바뀐 내역 개수 */
}

/* ================= 거래 ================= */

int ledger_add_tx(Ledger *L, const Transaction *t)
{
    if (!cm_valid_date(t->date) || t->amount <= 0) return -1;
    if (L->ntx == L->captx) {
        int cap = L->captx ? L->captx * 2 : 64;
        Transaction *p = realloc(L->txs, sizeof(Transaction) * cap);
        if (!p) return -1;
        L->txs = p;
        L->captx = cap;
    }
    Transaction nt = *t;
    cm_sanitize(nt.category);
    cm_sanitize(nt.memo);

    /* 날짜 순서를 유지하며 삽입 */
    int pos = L->ntx;
    while (pos > 0 && strcmp(L->txs[pos - 1].date, nt.date) > 0) pos--;
    memmove(&L->txs[pos + 1], &L->txs[pos], sizeof(Transaction) * (L->ntx - pos));
    L->txs[pos] = nt;
    L->ntx++;
    return pos;
}

int ledger_del_tx(Ledger *L, int i)
{
    if (i < 0 || i >= L->ntx) return -1;
    memmove(&L->txs[i], &L->txs[i + 1], sizeof(Transaction) * (L->ntx - i - 1));
    L->ntx--;
    return 0;
}

static void add_res(Ledger *L, const ReserveRecord *r)
{
    if (L->nres == L->capres) {
        int cap = L->capres ? L->capres * 2 : 16;
        ReserveRecord *p = realloc(L->res, sizeof(ReserveRecord) * cap);
        if (!p) return;
        L->res = p;
        L->capres = cap;
    }
    L->res[L->nres++] = *r;
}

/* ================= 파일 입출력 ================= */

static void path_of(const Ledger *L, const char *file, char *out, size_t n)
{
    snprintf(out, n, "%s/%s", L->dir, file);
}

static void default_data(Ledger *L, const char *today)
{
    /* 처음 실행할 때 보여줄 예시 카테고리 (사용자가 자유롭게 수정/삭제) */
    const Category defs[] = {
        {"교통 정기권", CAT_FIXED, 30000, 1},
        {"구독료", CAT_FIXED, 15000, 10},
        {"통신비", CAT_FIXED, 55000, 25},
        {"식비", CAT_VARIABLE, 300000, 0},
        {"카페·간식", CAT_VARIABLE, 80000, 0},
        {"생활용품", CAT_VARIABLE, 50000, 0},
        {"비상금(옷·경조사·경험)", CAT_IRREGULAR, 70000, 0},
        {"용돈", CAT_INCOME, 500000, 0},
        {"아르바이트", CAT_INCOME, 300000, 0},
    };
    for (size_t i = 0; i < sizeof defs / sizeof defs[0]; i++) ledger_set_cat(L, &defs[i]);
    L->set.warn = 5;
    L->set.danger = 15;
    L->set.reserve_init = 0;
    cm_month_of(today, L->set.start);
}

static void clear_data(Ledger *L)
{
    L->ncat = L->ntx = L->nres = 0;
    L->set.warn = 5;
    L->set.danger = 15;
    L->set.reserve_init = 0;
    L->set.start[0] = '\0';
}

int ledger_reload(Ledger *L)
{
    char path[640], line[1024], *f[8];
    FILE *fp;
    int have_cats = 0;
    clear_data(L);

    path_of(L, "categories.txt", path, sizeof path);
    if ((fp = fopen(path, "r"))) {
        have_cats = 1;
        while (fgets(line, sizeof line, fp)) {
            chomp(line);
            if (line[0] == '#' || line[0] == '\0') continue;
            if (split_line(line, f, 8) < 4) continue;
            Category c = {0};
            copy_str(c.name, f[0], NAME_LEN);
            int t = cat_type_from_name(f[1]);
            c.type = t < 0 ? CAT_VARIABLE : (CatType)t;
            c.budget = atol(f[2]);
            c.day = atoi(f[3]);
            ledger_set_cat(L, &c);
        }
        fclose(fp);
    }

    path_of(L, "transactions.txt", path, sizeof path);
    if ((fp = fopen(path, "r"))) {
        while (fgets(line, sizeof line, fp)) {
            chomp(line);
            if (line[0] == '#' || line[0] == '\0') continue;
            int n = split_line(line, f, 8);
            if (n < 4) continue;
            Transaction t = {0};
            copy_str(t.date, f[0], DATE_LEN);
            t.is_income = strcmp(f[1], "수입") == 0;
            copy_str(t.category, f[2], NAME_LEN);
            t.amount = atol(f[3]);
            copy_str(t.memo, n > 4 ? f[4] : "", MEMO_LEN);
            ledger_add_tx(L, &t);
        }
        fclose(fp);
    }

    path_of(L, "reserve.txt", path, sizeof path);
    if ((fp = fopen(path, "r"))) {
        while (fgets(line, sizeof line, fp)) {
            chomp(line);
            if (line[0] == '#' || line[0] == '\0') continue;
            if (split_line(line, f, 8) < 5) continue;
            ReserveRecord r = {0};
            copy_str(r.month, f[0], MONTH_LEN);
            r.allocated = atol(f[1]);
            r.saved = atol(f[2]);
            r.used = atol(f[3]);
            r.balance = atol(f[4]);
            add_res(L, &r);
        }
        fclose(fp);
    }

    path_of(L, "settings.txt", path, sizeof path);
    if ((fp = fopen(path, "r"))) {
        while (fgets(line, sizeof line, fp)) {
            chomp(line);
            char *eq = strchr(line, '=');
            if (!eq) continue;
            *eq = '\0';
            const char *k = line, *v = eq + 1;
            if (!strcmp(k, "warn")) L->set.warn = atoi(v);
            else if (!strcmp(k, "danger")) L->set.danger = atoi(v);
            else if (!strcmp(k, "reserve_init")) L->set.reserve_init = atol(v);
            else if (!strcmp(k, "start")) copy_str(L->set.start, v, MONTH_LEN);
        }
        fclose(fp);
    }
    return have_cats;
}

/* 임시 파일에 쓰고 rename 해서 저장 중에 꺼져도 원본이 깨지지 않게 한다. 권한은 600 */
static FILE *open_tmp(const Ledger *L, const char *file, char *tmp, size_t n)
{
    snprintf(tmp, n, "%s/.%s.tmp", L->dir, file);
    FILE *fp = fopen(tmp, "w");
    if (fp) fchmod(fileno(fp), S_IRUSR | S_IWUSR);
    return fp;
}

static int commit_tmp(const Ledger *L, FILE *fp, const char *tmp, const char *file)
{
    char path[640];
    if (fclose(fp) != 0) return -1;
    path_of(L, file, path, sizeof path);
    return rename(tmp, path);
}

int ledger_save(Ledger *L)
{
    char tmp[640];
    FILE *fp;
    int rc = 0;

    if ((fp = open_tmp(L, "categories.txt", tmp, sizeof tmp))) {
        fprintf(fp, "# 이름|유형(고정/변동/비정기/수입)|월예산|결제일\n");
        for (int i = 0; i < L->ncat; i++)
            fprintf(fp, "%s|%s|%ld|%d\n", L->cats[i].name, cat_type_name(L->cats[i].type),
                    L->cats[i].budget, L->cats[i].day);
        rc |= commit_tmp(L, fp, tmp, "categories.txt");
    } else rc = -1;

    if ((fp = open_tmp(L, "transactions.txt", tmp, sizeof tmp))) {
        fprintf(fp, "# 날짜|수입/지출|카테고리|금액|메모\n");
        for (int i = 0; i < L->ntx; i++) {
            const Transaction *t = &L->txs[i];
            fprintf(fp, "%s|%s|%s|%ld|%s\n", t->date, t->is_income ? "수입" : "지출", t->category,
                    t->amount, t->memo);
        }
        rc |= commit_tmp(L, fp, tmp, "transactions.txt");
    } else rc = -1;

    if ((fp = open_tmp(L, "reserve.txt", tmp, sizeof tmp))) {
        fprintf(fp, "# 월|목표적립|실제적립|사용|월말잔액\n");
        for (int i = 0; i < L->nres; i++)
            fprintf(fp, "%s|%ld|%ld|%ld|%ld\n", L->res[i].month, L->res[i].allocated, L->res[i].saved,
                    L->res[i].used, L->res[i].balance);
        rc |= commit_tmp(L, fp, tmp, "reserve.txt");
    } else rc = -1;

    if ((fp = open_tmp(L, "settings.txt", tmp, sizeof tmp))) {
        fprintf(fp, "warn=%d\ndanger=%d\nreserve_init=%ld\nstart=%s\n", L->set.warn, L->set.danger,
                L->set.reserve_init, L->set.start);
        rc |= commit_tmp(L, fp, tmp, "settings.txt");
    } else rc = -1;

    return rc;
}

int ledger_open(Ledger *L, const char *dir)
{
    memset(L, 0, sizeof *L);
    copy_str(L->dir, dir, sizeof L->dir);
    if (mkdir(L->dir, S_IRWXU) != 0 && errno != EEXIST) return -1;
    if (!ledger_reload(L)) {
        char today[DATE_LEN];
        cm_today(today);
        default_data(L, today);
        if (ledger_save(L) != 0) return -1;
    }
    if (L->set.start[0] == '\0') {
        char today[DATE_LEN];
        cm_today(today);
        cm_month_of(today, L->set.start);
    }
    return 0;
}

void cm_default_dir(char *out, size_t n)
{
    const char *env = getenv("CM_DATA");
    if (env && *env) {
        copy_str(out, env, n);
        return;
    }
    char exe[512];
    ssize_t len = readlink("/proc/self/exe", exe, sizeof exe - 1);
    if (len > 0) {
        exe[len] = '\0';
        char *slash = strrchr(exe, '/');
        if (slash) *slash = '\0';
        snprintf(out, n, "%s/data", exe);
    } else {
        copy_str(out, "data", n);
    }
}

int ledger_startup(Ledger *L, const char *dir, const char *today)
{
    if (ledger_open(L, dir) != 0) return -1;
    int changed = ledger_apply_fixed(L, today);
    changed += ledger_close_months(L, today);
    if (changed > 0 && ledger_save(L) != 0) return -1;
    return changed;
}

void ledger_free(Ledger *L)
{
    free(L->cats);
    free(L->txs);
    free(L->res);
    memset(L, 0, sizeof *L);
}

/* ================= 집계 ================= */

static CatType type_of(const Ledger *L, const char *cat)
{
    int i = ledger_find_cat(L, cat);
    return i < 0 ? CAT_VARIABLE : L->cats[i].type; /* 삭제된 카테고리는 변동으로 취급 */
}

static long sum_budget(const Ledger *L, CatType type)
{
    long s = 0;
    for (int i = 0; i < L->ncat; i++)
        if (L->cats[i].type == type) s += L->cats[i].budget;
    return s;
}

long ledger_month_spent(const Ledger *L, const char *month, CatType type)
{
    long s = 0;
    for (int i = 0; i < L->ntx; i++) {
        const Transaction *t = &L->txs[i];
        if (t->is_income || strncmp(t->date, month, 7) != 0) continue;
        if (type_of(L, t->category) == type) s += t->amount;
    }
    return s;
}

static long cat_month_spent(const Ledger *L, const char *month, const char *cat)
{
    long s = 0;
    for (int i = 0; i < L->ntx; i++) {
        const Transaction *t = &L->txs[i];
        if (!t->is_income && strncmp(t->date, month, 7) == 0 && strcmp(t->category, cat) == 0)
            s += t->amount;
    }
    return s;
}

/* ================= 자동 처리 ================= */

int ledger_apply_fixed(Ledger *L, const char *today)
{
    int y, m, d, added = 0;
    char month[MONTH_LEN];
    if (!cm_parse_date(today, &y, &m, &d)) return 0;
    cm_month_of(today, month);
    int dim = cm_days_in_month(y, m);

    for (int i = 0; i < L->ncat; i++) {
        Category c = L->cats[i]; /* add_tx 가 배열을 옮기지 않지만 복사해서 안전하게 */
        if (c.type != CAT_FIXED || c.budget <= 0) continue;
        int pay = c.day > dim ? dim : (c.day < 1 ? 1 : c.day); /* 31일 결제 -> 30일까지인 달은 30일 */
        if (d < pay) continue;
        if (cat_month_spent(L, month, c.name) > 0) continue; /* 이번 달 이미 기록됨 */
        Transaction t = {0};
        snprintf(t.date, DATE_LEN, "%s-%02d", month, pay);
        t.is_income = 0;
        copy_str(t.category, c.name, NAME_LEN);
        t.amount = c.budget;
        copy_str(t.memo, "[자동] 고정지출", MEMO_LEN);
        if (ledger_add_tx(L, &t) >= 0) added++;
    }
    return added;
}

int ledger_close_months(Ledger *L, const char *today)
{
    char cur[MONTH_LEN], m[MONTH_LEN];
    int closed = 0;
    cm_month_of(today, cur);
    if (L->nres > 0) cm_next_month(L->res[L->nres - 1].month, m);
    else copy_str(m, L->set.start, MONTH_LEN);

    long var_budget = sum_budget(L, CAT_VARIABLE);
    long alloc = sum_budget(L, CAT_IRREGULAR);

    for (int guard = 0; strcmp(m, cur) < 0 && guard < 240; guard++) {
        long prev = L->nres > 0 ? L->res[L->nres - 1].balance : L->set.reserve_init;
        long used = ledger_month_spent(L, m, CAT_IRREGULAR);
        long var = ledger_month_spent(L, m, CAT_VARIABLE);
        long over = var > var_budget ? var - var_budget : 0; /* 변동지출 초과분은 비상금 적립에서 뺀다 */
        ReserveRecord r = {0};
        copy_str(r.month, m, MONTH_LEN);
        r.allocated = alloc;
        r.saved = alloc - over;
        r.used = used;
        r.balance = prev + r.saved - used;
        add_res(L, &r);
        closed++;
        char nx[MONTH_LEN];
        cm_next_month(m, nx);
        copy_str(m, nx, MONTH_LEN);
    }
    return closed;
}

/* ================= 분석 ================= */

const char *status_name(Status s)
{
    switch (s) {
    case ST_SAFE: return "안전";
    case ST_CAUTION: return "주의";
    case ST_DANGER: return "위험";
    case ST_OVER: return "초과";
    default: return "-";
    }
}

const char *status_icon(Status s)
{
    switch (s) {
    case ST_SAFE: return "🟢";
    case ST_CAUTION: return "🟡";
    case ST_DANGER: return "🔴";
    case ST_OVER: return "⛔";
    default: return "⚪";
    }
}

static long round_l(double v) { return (long)(v >= 0 ? v + 0.5 : v - 0.5); }

#define WARN(A, ...)                                                                      \
    do {                                                                                  \
        if ((A)->nwarn < 24) snprintf((A)->warnings[(A)->nwarn++], 256, __VA_ARGS__);   \
    } while (0)

void analyze(const Ledger *L, const char *today, Analysis *A)
{
    char b1[32], b2[32], b3[32];
    int y, m, d;
    memset(A, 0, sizeof *A);
    if (!cm_parse_date(today, &y, &m, &d)) return;
    cm_month_of(today, A->month);
    A->day = d;
    A->days_in_month = cm_days_in_month(y, m);
    A->remaining_days = A->days_in_month - d;
    A->elapsed = d * 100.0 / A->days_in_month;

    for (int i = 0; i < L->ntx; i++) {
        const Transaction *t = &L->txs[i];
        if (strncmp(t->date, A->month, 7) != 0) continue;
        if (t->is_income) A->income += t->amount;
        else A->expense += t->amount;
    }
    A->balance = A->income - A->expense;

    A->fixed_budget = sum_budget(L, CAT_FIXED);
    A->var_budget = sum_budget(L, CAT_VARIABLE);
    A->irr_alloc = sum_budget(L, CAT_IRREGULAR);
    A->total_budget = A->fixed_budget + A->var_budget + A->irr_alloc;
    A->var_spent = ledger_month_spent(L, A->month, CAT_VARIABLE);
    A->irr_spent = ledger_month_spent(L, A->month, CAT_IRREGULAR);

    /* 카테고리별 상태 */
    A->stats = calloc((size_t)(L->ncat > 0 ? L->ncat : 1), sizeof(CatStat));
    for (int i = 0; i < L->ncat; i++) {
        const Category *c = &L->cats[i];
        if (c->type == CAT_INCOME) continue;
        CatStat *s = &A->stats[A->nstats++];
        s->cat = c;
        s->spent = cat_month_spent(L, A->month, c->name);
        s->usage = c->budget > 0 ? s->spent * 100.0 / c->budget : 0;
        s->gap = s->usage - A->elapsed;
        s->status = ST_NONE;
        if (c->type == CAT_FIXED) {
            s->paid = s->spent > 0;
            if (s->paid) A->fixed_paid += s->spent;
            else A->fixed_unpaid += c->budget;
        } else if (c->type == CAT_VARIABLE && c->budget > 0) {
            if (s->usage > 100.0) s->status = ST_OVER;
            else if (s->gap > L->set.danger) s->status = ST_DANGER;
            else if (s->gap > L->set.warn) s->status = ST_CAUTION;
            else s->status = ST_SAFE;
        }
    }
    /* 삭제된 카테고리로 남아 있는 고정지출이 아닌 지출은 변동으로 집계됨 */

    /* 유형별 월말 예측 */
    A->var_pred = round_l((double)A->var_spent * A->days_in_month / d);
    A->month_end_pred = A->fixed_paid + A->fixed_unpaid + A->var_pred + A->irr_alloc;
    A->simple_pred = round_l((double)A->expense * A->days_in_month / d);

    int rd = A->remaining_days > 0 ? A->remaining_days : 1;
    long var_left = A->var_budget - A->var_spent;
    A->daily_recommend = var_left > 0 ? var_left / rd : 0;
    A->daily_avg = A->var_spent / d;

    /* 비상금 */
    A->reserve_prev = L->set.reserve_init;
    for (int i = 0; i < L->nres; i++)
        if (strcmp(L->res[i].month, A->month) < 0) A->reserve_prev = L->res[i].balance;
    A->reserve_now = A->reserve_prev + A->irr_alloc - A->irr_spent;
    A->pred_overspend = A->var_pred > A->var_budget ? A->var_pred - A->var_budget : 0;
    if (A->irr_alloc > 0) {
        A->saving_rate = (A->irr_alloc - A->pred_overspend) * 100.0 / A->irr_alloc;
        if (A->saving_rate < 0) A->saving_rate = 0;
    }

    /* 경고 문구 */
    for (int i = 0; i < A->nstats; i++) {
        const CatStat *s = &A->stats[i];
        if (s->status == ST_OVER)
            WARN(A, "%s %s: 예산 %s원을 넘었어요 (%.0f%% 사용)", status_icon(s->status), s->cat->name,
                 won(s->cat->budget, b1, sizeof b1), s->usage);
        else if (s->status == ST_DANGER || s->status == ST_CAUTION)
            WARN(A, "%s %s: 예산의 %.0f%% 사용 (경과율보다 %.1f%%p 높음)", status_icon(s->status),
                 s->cat->name, s->usage, s->gap);
    }
    if (A->month_end_pred > A->total_budget)
        WARN(A, "⚠️ 월말 예상 지출 %s원 — 예산 %s원보다 %s원 초과 예상", won(A->month_end_pred, b1, sizeof b1),
             won(A->total_budget, b2, sizeof b2), won(A->month_end_pred - A->total_budget, b3, sizeof b3));
    if (A->pred_overspend > 0 && A->irr_alloc > 0)
        WARN(A, "💰 이대로면 비상금 적립이 %s원 줄어요 (적립 달성률 %.0f%%)",
             won(A->pred_overspend, b1, sizeof b1), A->saving_rate);
    if (A->daily_avg > A->daily_recommend)
        WARN(A, "📉 하루 평균 %s원 → 권장 %s원: 하루 %s원 줄이기", won(A->daily_avg, b1, sizeof b1),
             won(A->daily_recommend, b2, sizeof b2), won(A->daily_avg - A->daily_recommend, b3, sizeof b3));
    if (A->reserve_now < 0)
        WARN(A, "⛔ 비상금이 %s원 부족해요", won(-A->reserve_now, b1, sizeof b1));
}

void analysis_free(Analysis *A)
{
    free(A->stats);
    A->stats = NULL;
    A->nstats = 0;
}

/* ================= 리포트 ================= */

static int cmp_spent_desc(const void *a, const void *b)
{
    long x = ((const CatStat *)a)->spent, y = ((const CatStat *)b)->spent;
    return (y > x) - (y < x);
}

void write_report(const Ledger *L, const char *today, FILE *out)
{
    Analysis A;
    char b1[32], b2[32], b3[32], prev[MONTH_LEN];
    analyze(L, today, &A);
    cm_prev_month(A.month, prev);

    fprintf(out, "==============================================\n");
    fprintf(out, " 가계부 월별 리포트 (%s)\n", A.month);
    fprintf(out, " 기준일 %s | %d일 중 %d일 경과 (%.1f%%)\n", today, A.days_in_month, A.day, A.elapsed);
    fprintf(out, "==============================================\n\n");

    fprintf(out, "[수입과 지출]\n");
    fprintf(out, "  총수입   %s원\n", won(A.income, b1, sizeof b1));
    fprintf(out, "  총지출   %s원\n", won(A.expense, b1, sizeof b1));
    fprintf(out, "  잔액     %s원\n\n", won(A.balance, b1, sizeof b1));

    CatStat *sorted = malloc(sizeof(CatStat) * (size_t)(A.nstats > 0 ? A.nstats : 1));
    memcpy(sorted, A.stats, sizeof(CatStat) * A.nstats);
    qsort(sorted, A.nstats, sizeof(CatStat), cmp_spent_desc);

    fprintf(out, "[카테고리별 지출] (많이 쓴 순)\n");
    for (int i = 0; i < A.nstats; i++) {
        const CatStat *s = &sorted[i];
        double share = A.expense > 0 ? s->spent * 100.0 / A.expense : 0;
        fprintf(out, "  - %s(%s): %s원 / 예산 %s원 (%.1f%%), 지출 비율 %.1f%%", s->cat->name,
                cat_type_name(s->cat->type), won(s->spent, b1, sizeof b1), won(s->cat->budget, b2, sizeof b2),
                s->usage, share);
        if (s->cat->type == CAT_VARIABLE) fprintf(out, " %s%s", status_icon(s->status), status_name(s->status));
        else if (s->cat->type == CAT_FIXED) fprintf(out, " %s", s->paid ? "[결제완료]" : "[결제예정]");
        fputc('\n', out);
    }
    if (A.nstats > 0 && sorted[0].spent > 0)
        fprintf(out, "  ▶ 가장 많이 쓴 항목: %s (%s원)\n", sorted[0].cat->name, won(sorted[0].spent, b1, sizeof b1));
    fputc('\n', out);

    fprintf(out, "[지난달(%s)과 비교]\n", prev);
    for (int i = 0; i < A.nstats; i++) {
        const CatStat *s = &sorted[i];
        long last = cat_month_spent(L, prev, s->cat->name);
        long diff = s->spent - last;
        fprintf(out, "  - %s: 지난달 %s원 → 이번 달 %s원 (%s%s원)\n", s->cat->name, won(last, b1, sizeof b1),
                won(s->spent, b2, sizeof b2), diff >= 0 ? "+" : "", won(diff, b3, sizeof b3));
    }
    fputc('\n', out);

    fprintf(out, "[월말 예측]\n");
    fprintf(out, "  기존 방식 (전체 지출 ÷ 경과일 × 일수): %s원\n", won(A.simple_pred, b1, sizeof b1));
    fprintf(out, "  유형별 예측: 고정 %s + 변동 %s + 비상금 적립 %s\n",
            won(A.fixed_paid + A.fixed_unpaid, b1, sizeof b1), won(A.var_pred, b2, sizeof b2),
            won(A.irr_alloc, b3, sizeof b3));
    fprintf(out, "  → 월말 예상 지출 %s원 / 예산 %s원\n", won(A.month_end_pred, b1, sizeof b1),
            won(A.total_budget, b2, sizeof b2));
    fprintf(out, "  변동지출 예측 %s원 / 변동 예산 %s원\n", won(A.var_pred, b1, sizeof b1),
            won(A.var_budget, b2, sizeof b2));
    fprintf(out, "  하루 권장 지출액 %s원 (남은 %d일), 현재 하루 평균 %s원\n\n", won(A.daily_recommend, b1, sizeof b1),
            A.remaining_days, won(A.daily_avg, b2, sizeof b2));

    fprintf(out, "[비상금]\n");
    fprintf(out, "  지난달까지 %s원 + 이번 달 적립 %s원 - 사용 %s원\n", won(A.reserve_prev, b1, sizeof b1),
            won(A.irr_alloc, b2, sizeof b2), won(A.irr_spent, b3, sizeof b3));
    fprintf(out, "  → 현재 잔액 %s원, 예상 적립 달성률 %.0f%%\n\n", won(A.reserve_now, b1, sizeof b1), A.saving_rate);

    fprintf(out, "[경고]\n");
    if (A.nwarn == 0) fprintf(out, "  없음 — 잘 관리하고 있어요!\n");
    for (int i = 0; i < A.nwarn; i++) fprintf(out, "  %s\n", A.warnings[i]);

    free(sorted);
    analysis_free(&A);
}

int save_report_fork(const Ledger *L, const char *today, char *path_out, size_t n)
{
    char dir[640], month[MONTH_LEN];
    snprintf(dir, sizeof dir, "%s/reports", L->dir);
    if (mkdir(dir, S_IRWXU) != 0 && errno != EEXIST) return -1;
    cm_month_of(today, month);
    snprintf(path_out, n, "%s/report_%s.txt", dir, month);

    fflush(NULL);
    pid_t pid = fork(); /* 리포트 작성은 자식 프로세스가 맡고, 부모는 waitpid() 로 결과를 받는다 */
    if (pid < 0) return -1;
    if (pid == 0) {
        FILE *fp = fopen(path_out, "w");
        if (!fp) _exit(1);
        fchmod(fileno(fp), S_IRUSR | S_IWUSR);
        write_report(L, today, fp);
        fclose(fp);
        _exit(0);
    }
    return (int)pid;
}
