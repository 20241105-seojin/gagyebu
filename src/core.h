/*
 * 가계부 - 핵심 로직 (터미널 / GUI 공통: 데이터, 계산, 리포트)
 *
 * 참고 코드: https://github.com/artificialsahil/EXPENSE-TRACKER
 *   (expense_tracker.c: 지출 추가/조회/합계/파일 저장)
 * 위 코드의 "기록 -> 합계 -> 파일 저장" 구조를 바탕으로
 * 사용자 정의 카테고리, 고정/변동/비정기 구분, 비상금, 상태 경고,
 * 유형별 월말 예측, 파일 불러오기, 삭제 기능을 추가했다.
 */
#ifndef CORE_H
#define CORE_H

#include <stdio.h>

#define NAME_LEN 64
#define MEMO_LEN 128
#define DATE_LEN 11 /* YYYY-MM-DD */
#define MONTH_LEN 8 /* YYYY-MM */

/* 카테고리 유형 */
typedef enum {
    CAT_FIXED = 0,     /* 고정: 통신비, 구독료 - 결제일에 정해진 금액 */
    CAT_VARIABLE = 1,  /* 변동: 식비, 카페 - 소비 속도로 예측 */
    CAT_IRREGULAR = 2, /* 비정기: 옷, 경조사, 경험 - 예측하지 않고 비상금으로 관리 */
    CAT_INCOME = 3     /* 수입: 용돈, 아르바이트 */
} CatType;

/* 상태 판단 결과 */
typedef enum {
    ST_NONE = 0, /* 판단 대상 아님 */
    ST_SAFE,     /* 안전 */
    ST_CAUTION,  /* 주의 */
    ST_DANGER,   /* 위험 */
    ST_OVER      /* 초과 */
} Status;

typedef struct {
    char name[NAME_LEN];
    CatType type;
    long budget; /* 월 예산 (비정기: 월 적립액, 수입: 예상 수입) */
    int day;     /* 고정지출 결제일 (1~31), 그 외 0 */
} Category;

typedef struct {
    char date[DATE_LEN];
    int is_income; /* 1: 수입, 0: 지출 */
    char category[NAME_LEN];
    long amount; /* 원 단위 정수 (기존 코드의 float/$ 대신) */
    char memo[MEMO_LEN];
} Transaction;

typedef struct {
    char month[MONTH_LEN];
    long allocated; /* 목표 적립액 */
    long saved;     /* 실제 적립액 (변동지출 초과분 차감 후) */
    long used;      /* 비정기 지출로 사용한 금액 */
    long balance;   /* 월말 비상금 잔액 */
} ReserveRecord;

typedef struct {
    int warn;          /* 주의 기준 (%p), 기본 5 */
    int danger;        /* 위험 기준 (%p), 기본 15 */
    long reserve_init; /* 시작할 때 이미 모아 둔 비상금 */
    char start[MONTH_LEN]; /* 사용 시작 월 */
} Settings;

typedef struct {
    Category *cats;
    int ncat, capcat;
    Transaction *txs; /* 기존 코드의 고정 배열(100개) 대신 동적 배열 */
    int ntx, captx;
    ReserveRecord *res;
    int nres, capres;
    Settings set;
    char dir[512];
} Ledger;

/* 카테고리 하나의 이번 달 현황 */
typedef struct {
    const Category *cat;
    long spent;
    double usage;   /* 예산 사용률 % */
    double gap;     /* 사용률 - 경과율 (%p) */
    Status status;
    int paid;       /* 고정지출: 이번 달 결제 여부 */
} CatStat;

/* 이번 달 전체 분석 결과 */
typedef struct {
    char month[MONTH_LEN];
    int day, days_in_month, remaining_days;
    double elapsed;         /* 경과율 % */

    long income, expense, balance;
    long total_budget;      /* 모든 지출 카테고리 예산 합 */
    long fixed_budget, var_budget, irr_alloc;
    long fixed_paid, fixed_unpaid;
    long var_spent, irr_spent;

    long var_pred;          /* 변동지출 월말 예측 */
    long month_end_pred;    /* 고정 + 변동예측 + 비상금 적립 */
    long simple_pred;       /* 기존 방식: 전체 지출 / 경과일 * 일수 */
    long daily_recommend;   /* 하루 권장 지출액 */
    long daily_avg;         /* 현재 하루 평균 변동지출 */

    long reserve_prev;      /* 지난달까지 비상금 잔액 */
    long reserve_now;       /* 현재 비상금 잔액 */
    long pred_overspend;    /* 변동지출 예상 초과액 */
    double saving_rate;     /* 예상 적립 달성률 % */

    CatStat *stats;
    int nstats;

    char warnings[24][256]; /* 사용자에게 보여줄 경고 문구 */
    int nwarn;
} Analysis;

/* ---- 날짜 ---- */
void cm_today(char out[DATE_LEN]); /* 환경변수 CM_TODAY 가 있으면 그 날짜 사용 (시연/테스트용) */
int cm_days_in_month(int y, int m);
int cm_parse_date(const char *s, int *y, int *m, int *d);
int cm_valid_date(const char *s);
void cm_month_of(const char *date, char out[MONTH_LEN]);
void cm_prev_month(const char *month, char out[MONTH_LEN]);
void cm_next_month(const char *month, char out[MONTH_LEN]);

/* ---- 파일 ---- */
void cm_default_dir(char *out, size_t n); /* CM_DATA 환경변수, 없으면 실행 파일 옆 data/ */
int ledger_startup(Ledger *L, const char *dir, const char *today); /* 열기 + 고정지출 자동 등록 + 지난달 정산 */
int ledger_open(Ledger *L, const char *dir); /* 파일이 없으면 기본 카테고리 생성 */
void ledger_free(Ledger *L);
int ledger_reload(Ledger *L);
int ledger_save(Ledger *L); /* 모든 데이터 파일 저장, chmod 600 */

/* ---- 카테고리 ---- */
const char *cat_type_name(CatType t);
int cat_type_from_name(const char *s);
int ledger_find_cat(const Ledger *L, const char *name);
int ledger_set_cat(Ledger *L, const Category *c); /* 같은 이름이 있으면 수정 */
int ledger_del_cat(Ledger *L, const char *name);
int ledger_rename_cat(Ledger *L, const char *old_name, const char *new_name);

/* ---- 거래 ---- */
int ledger_add_tx(Ledger *L, const Transaction *t);
int ledger_del_tx(Ledger *L, int index);
void cm_sanitize(char *s); /* 파일 구분자 '|' 와 줄바꿈 제거 */

/* ---- 자동 처리 ---- */
int ledger_apply_fixed(Ledger *L, const char *today); /* 결제일 지난 고정지출 자동 등록, 등록 개수 반환 */
int ledger_close_months(Ledger *L, const char *today); /* 지난 달 비상금 정산 */
long ledger_month_spent(const Ledger *L, const char *month, CatType type);

/* ---- 분석 ---- */
void analyze(const Ledger *L, const char *today, Analysis *A);
void analysis_free(Analysis *A);
const char *status_name(Status s);
const char *status_icon(Status s);

/* ---- 리포트 ---- */
void write_report(const Ledger *L, const char *today, FILE *out);
int save_report_fork(const Ledger *L, const char *today, char *path_out, size_t n); /* fork 로 자식 프로세스에서 저장 */

/* 금액 쉼표 표기: 1234567 -> "1,234,567" */
const char *won(long v, char *buf, size_t n);

#endif
