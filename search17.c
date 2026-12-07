/*
 * 과제 17: 보간 탐색과 색인 검색의 성능 분석
 *  - CSV(학번, 이름, 성별, 국어, 영어, 수학)를 읽고 총점(국어+영어+수학)을 계산해 총점 오름차순으로 정렬
 *  - [실험 1] 이진 탐색 vs 보간 탐색 (성공/실패 검색, 비교 횟수와 실행시간)
 *  - [실험 2] 색인표 크기 m에 따른 색인 검색 성능 (색인표 생성 비용은 따로 측정)
 *
 * 비교 횟수 기준 (세 방법 모두 같음)
 *  - "검색 키와 배열(또는 색인표) 원소를 비교한 횟수"를 센다. 원소 1개를 확인하면 1회.
 *  - 총점이 같은 학생이 여러 명이므로, 키와 같은 원소를 하나 찾은 뒤 왼쪽/오른쪽으로
 *    같은 총점이 끝날 때까지 확인한다(수집 단계). 이 확인도 1개당 1회로 세며 세 방법이 똑같이 적용한다.
 *  - 반복문의 인덱스 검사, 보간 위치를 계산하는 산술(분모가 0인지 확인 포함)은 세지 않는다.

 */


#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <math.h>

#define LINE_LEN 512
#define NAME_LEN 64

/* ---------------- 비교 횟수 카운터 ---------------- */
static long long g_idx = 0;   /* 색인표 탐색 비교 */
static long long g_blk = 0;   /* 구간 내부 순차 탐색 비교 */
static long long g_loc = 0;   /* 이진/보간 탐색에서 키와 원소를 비교한 횟수 */
static long long g_col = 0;   /* 같은 총점을 모두 모으는 수집 단계 비교 */
static volatile long long g_sink = 0;   /* 최적화로 검색이 지워지는 것을 막기 위한 값 */

/* 키와 원소 비교 (호출 1번 = 비교 1회): x < key 이면 -1, 같으면 0, 크면 1 */
static int cmp3(int x, int key, long long *counter)
{
    (*counter)++;
    return (x > key) - (x < key);
}

/* ---------------- 데이터 ---------------- */
static const int *g_a;      /* 총점 오름차순으로 정렬된 배열 */
static int g_n;
static int g_first;         /* 마지막 검색에서 찾은 첫 위치 (검증용) */

static int int_cmp(const void *x, const void *y)
{
    int a = *(const int *)x, b = *(const int *)y;
    return (a > b) - (a < b);
}

static void trim_newline(char *s)
{
    size_t len = strlen(s);
    while (len > 0 && (s[len - 1] == '\n' || s[len - 1] == '\r'))
        s[--len] = '\0';
}

/* CSV를 읽어 학생별 총점을 파일에 나온 순서대로 돌려준다. */
static int *read_totals(const char *filename, int *out_n)
{
    FILE *fp = fopen(filename, "r");
    char line[LINE_LEN], name[NAME_LEN], gender;
    int id, kor, eng, math, n = 0, capacity = 1024, line_no = 1;
    int *tot;

    if (fp == NULL) {
        fprintf(stderr, "파일을 열 수 없습니다: %s\n", filename);
        exit(1);
    }
    tot = (int *)malloc(sizeof(int) * capacity);
    if (tot == NULL) {
        fprintf(stderr, "메모리 할당 실패\n");
        exit(1);
    }

    if (fgets(line, sizeof(line), fp) == NULL) {    /* 첫 줄(헤더) 건너뛰기 */
        fprintf(stderr, "빈 파일입니다\n");
        exit(1);
    }
    while (fgets(line, sizeof(line), fp) != NULL) {
        line_no++;
        trim_newline(line);
        if (line[0] == '\0')
            continue;
        if (sscanf(line, "%d,%63[^,],%c,%d,%d,%d", &id, name, &gender, &kor, &eng, &math) != 6) {
            fprintf(stderr, "%d번째 줄 형식 오류, 건너뜀: %s\n", line_no, line);
            continue;
        }
        if (n == capacity) {
            int *bigger;
            capacity *= 2;
            bigger = (int *)realloc(tot, sizeof(int) * capacity);
            if (bigger == NULL) {
                fprintf(stderr, "메모리 할당 실패\n");
                exit(1);
            }
            tot = bigger;
        }
        tot[n++] = kor + eng + math;
    }
    fclose(fp);
    *out_n = n;
    return tot;
}

/* ---------------- 같은 총점 모으기 (세 방법 공통) ---------------- */
/*
 * 위치 p에서 a[p] == key 임이 확인된 상태.
 * 왼쪽과 오른쪽으로 같은 총점이 끝날 때까지 한 칸씩 확인한다. (1칸 = 1회, 멈추게 한 칸도 1회)
 * 반환값: 총점이 key인 학생 수, g_first: 그 중 첫 위치
 */
static int collect_equal(int p, int key)
{
    int l = p, r = p;
    while (l > 0 && cmp3(g_a[l - 1], key, &g_col) == 0)
        l--;
    while (r < g_n - 1 && cmp3(g_a[r + 1], key, &g_col) == 0)
        r++;
    g_first = l;
    return r - l + 1;
}

/* ---------------- 이진 탐색 ---------------- */
/* 키와 같은 원소를 하나 찾는다. 확인한 원소 1개 = 비교 1회. 없으면 -1 */
static int binary_locate(int key)
{
    int lo = 0, hi = g_n - 1;
    while (lo <= hi) {
        int mid = lo + (hi - lo) / 2;
        int c = cmp3(g_a[mid], key, &g_loc);
        if (c == 0)
            return mid;
        if (c < 0)
            lo = mid + 1;
        else
            hi = mid - 1;
    }
    return -1;
}

/* ---------------- 보간 탐색 ---------------- */
/*
 * [lo, hi] 구간에서 키의 값에 비례하는 위치를 계산해서 그 원소를 확인한다.
 *   pos = lo + (key - a[lo]) * (hi - lo) / (a[hi] - a[lo])
 * 키가 구간 밖이면 pos가 lo나 hi로 맞춰지므로(범위 보정) 1번 확인으로 구간이 비어 끝난다.
 * a[lo] == a[hi] (구간의 값이 모두 같음)이면 한 번만 확인하고 끝낸다.
 */
static int interpolation_locate(int key)
{
    int lo = 0, hi = g_n - 1;
    while (lo <= hi) {
        long long den = (long long)g_a[hi] - g_a[lo];
        long long pos;
        int c;

        if (den == 0) {
            c = cmp3(g_a[lo], key, &g_loc);
            return (c == 0) ? lo : -1;
        }
        pos = lo + ((long long)(key - g_a[lo]) * (hi - lo)) / den;
        if (pos < lo) pos = lo;
        if (pos > hi) pos = hi;

        c = cmp3(g_a[pos], key, &g_loc);
        if (c == 0)
            return (int)pos;
        if (c < 0)
            lo = (int)pos + 1;
        else
            hi = (int)pos - 1;
    }
    return -1;
}

typedef int (*search_fn)(int key);

static int search_binary(int key)
{
    int p = binary_locate(key);
    return (p < 0) ? 0 : collect_equal(p, key);
}

static int search_interpolation(int key)
{
    int p = interpolation_locate(key);
    return (p < 0) ? 0 : collect_equal(p, key);
}

/* ---------------- 색인 검색 ---------------- */
typedef struct {
    int max;      /* 구간의 최대 총점 */
    int start;    /* 구간의 첫 데이터 위치 */
} IndexEntry;

static IndexEntry *g_tab = NULL;
static int g_m = 0;

/* 데이터를 m개의 연속된 구간으로 나눠 색인표를 만든다 (구간 크기는 최대 1 차이). 비교는 없고 값 복사 m번 */
static void build_index(IndexEntry *tab, int m)
{
    int b;
    for (b = 0; b < m; b++) {
        long long start = (long long)b * g_n / m;
        long long end = (long long)(b + 1) * g_n / m - 1;
        tab[b].max = g_a[end];
        tab[b].start = (int)start;
    }
}

/* 색인표를 처음부터 순차로 확인: max >= key 인 첫 구간 번호 (없으면 -1). 확인한 항목 1개 = 비교 1회 */
static int index_find_block(int key)
{
    int b;
    for (b = 0; b < g_m; b++) {
        g_idx++;
        if (g_tab[b].max >= key)
            return b;
    }
    return -1;
}

/* 구간 안에서 순차 탐색: 키와 같은 첫 원소 위치, 없으면 -1 */
static int index_scan_block(int b, int key)
{
    int start = g_tab[b].start;
    int end = ((b + 1 < g_m) ? g_tab[b + 1].start : g_n) - 1;
    int i;
    for (i = start; i <= end; i++) {
        int c = cmp3(g_a[i], key, &g_blk);
        if (c == 0)
            return i;
        if (c > 0)
            return -1;
    }
    return -1;
}

static int search_index_only(int key)      /* 색인표 탐색만 (시간 분리 측정용) */
{
    return index_find_block(key);
}

static int search_index(int key)
{
    int b = index_find_block(key), p;
    if (b < 0)
        return 0;
    p = index_scan_block(b, key);
    return (p < 0) ? 0 : collect_equal(p, key);
}

/* ---------------- 측정 도구 ---------------- */
static double now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1e9 + ts.tv_nsec;
}

/* keys를 reps번 반복 검색할 때 검색 1번당 평균 시간(ns) */
static double time_per_search(search_fn f, const int keys[], int nkeys, int reps)
{
    long long acc = 0;
    double t0, t1;
    int r, i;

    t0 = now_ns();
    for (r = 0; r < reps; r++)
        for (i = 0; i < nkeys; i++)
            acc += f(keys[i]);
    t1 = now_ns();
    g_sink += acc;
    return (t1 - t0) / ((double)reps * nkeys);
}

/* 여러 번(trials) 측정한 평균 */
static double mean_time(search_fn f, const int keys[], int nkeys, int reps, int trials)
{
    double sum = 0.0;
    int t;
    for (t = 0; t < trials; t++)
        sum += time_per_search(f, keys, nkeys, reps);
    return sum / trials;
}

typedef struct {
    double idx, blk, loc, col, total;   /* 검색 1번당 평균 비교 횟수 */
} CmpAvg;

/* 키 전체를 한 번씩 검색해서 평균 비교 횟수를 구한다. per_key_loc 이 NULL이 아니면 키별 "찾기" 비교 수를 저장 */
static CmpAvg measure_cmp(search_fn f, const int keys[], int nkeys, int per_key_loc[])
{
    CmpAvg r;
    long long si = 0, sb = 0, sl = 0, sc = 0;
    int i;
    for (i = 0; i < nkeys; i++) {
        long long i0 = g_idx, b0 = g_blk, l0 = g_loc, c0 = g_col;
        f(keys[i]);
        si += g_idx - i0;
        sb += g_blk - b0;
        sl += g_loc - l0;
        sc += g_col - c0;
        if (per_key_loc != NULL)
            per_key_loc[i] = (int)((g_idx - i0) + (g_blk - b0) + (g_loc - l0));
    }
    r.idx = (double)si / nkeys;
    r.blk = (double)sb / nkeys;
    r.loc = (double)sl / nkeys;
    r.col = (double)sc / nkeys;
    r.total = r.idx + r.blk + r.loc + r.col;
    return r;
}

/* ---------------- 정답 확인 ---------------- */
static int *truth_first = NULL, *truth_cnt = NULL;
static int max_total = 0;

static int verify(search_fn f, const int keys[], int nkeys)
{
    int i, bad = 0;
    for (i = 0; i < nkeys; i++) {
        int key = keys[i];
        int want_cnt = (key >= 0 && key <= max_total) ? truth_cnt[key] : 0;
        int got;
        g_first = -1;
        got = f(key);
        if (got != want_cnt)
            bad++;
        else if (want_cnt > 0 && g_first != truth_first[key])
            bad++;
    }
    return bad;
}

int main(int argc, char *argv[])
{
    const char *filename = (argc >= 2) ? argv[1] : "dataset_id_ascending_1.csv";
    const int m_list[] = { 1, 2, 5, 10, 20, 30, 50, 75, 100, 150, 200, 250, 300,
                           400, 500, 750, 1000, 2000, 5000 };
    const int num_m = sizeof(m_list) / sizeof(m_list[0]);
    int *tot_file, *a, n, i, t, k;
    int min_total, distinct = 0, mode_total = 0, mode_cnt = 0;
    double mean = 0.0, sd = 0.0;
    int *succ_keys, *fail_keys, nfail = 0;
    const int reps_succ = 5, reps_fail = 2000, trials = 5;

    /* 1. 데이터 준비 */
    tot_file = read_totals(filename, &n);
    if (n == 0) {
        printf("데이터가 없습니다.\n");
        return 1;
    }
    a = (int *)malloc(sizeof(int) * n);
    succ_keys = (int *)malloc(sizeof(int) * n);
    if (a == NULL || succ_keys == NULL) {
        fprintf(stderr, "메모리 할당 실패\n");
        return 1;
    }
    memcpy(a, tot_file, sizeof(int) * n);
    memcpy(succ_keys, tot_file, sizeof(int) * n);     /* 성공 키: 학생 한 명씩의 총점 (파일 순서) */
    qsort(a, n, sizeof(int), int_cmp);                /* 총점 오름차순 정렬 (검색 준비 단계이므로 비교 횟수는 세지 않음) */
    g_a = a;
    g_n = n;

    min_total = a[0];
    max_total = a[n - 1];
    truth_first = (int *)malloc(sizeof(int) * (max_total + 1));
    truth_cnt = (int *)calloc(max_total + 1, sizeof(int));
    for (i = n - 1; i >= 0; i--) {
        truth_first[a[i]] = i;
        truth_cnt[a[i]]++;
    }
    for (t = 0; t <= max_total; t++) {
        if (truth_cnt[t] > 0) {
            distinct++;
            if (truth_cnt[t] > mode_cnt) {
                mode_cnt = truth_cnt[t];
                mode_total = t;
            }
        }
    }
    for (i = 0; i < n; i++)
        mean += a[i];
    mean /= n;
    for (i = 0; i < n; i++)
        sd += (a[i] - mean) * (a[i] - mean);
    sd = sqrt(sd / n);

    /* 실패 키: 데이터에 없는 총점 (0~300 중 없는 값 + 300 초과 값 2개) */
    fail_keys = (int *)malloc(sizeof(int) * (302 + 2));
    for (t = 0; t <= 300; t++) {
        if (t > max_total || truth_cnt[t] == 0)
            fail_keys[nfail++] = t;
    }
    fail_keys[nfail++] = 301;
    fail_keys[nfail++] = 400;

    printf("Input File : %s\n", filename);
    printf("Students   : %d\n", n);
    printf("Total Score: min %d, max %d, mean %.1f, std dev %.1f\n", min_total, max_total, mean, sd);
    printf("Distinct Totals : %d (students per total: avg %.1f)\n", distinct, (double)n / distinct);
    printf("Most Common Total: %d (%d students)\n", mode_total, mode_cnt);
    printf("Absent Totals used as fail keys: %d (0~300 중 없는 값 + 301, 400)\n\n", nfail);

    printf("Total Score Distribution (30-point bins)\n");
    for (k = 0; k <= 300; k += 30) {
        int cnt = 0, hi_t = (k + 29 > max_total) ? max_total : k + 29;
        for (t = k; t <= hi_t; t++)
            cnt += truth_cnt[t];
        printf("%3d~%3d : %6d (%5.1f%%) ", k, (k + 29 > 300) ? 300 : k + 29, cnt, 100.0 * cnt / n);
        for (i = 0; i < (int)(cnt * 200.0 / n); i++)
            putchar('#');
        putchar('\n');
    }
    printf("\n");

    /* 정답 확인 (이진, 보간 + 이후 색인 검색은 m마다 확인) */
    {
        int bad = verify(search_binary, succ_keys, n) + verify(search_binary, fail_keys, nfail)
                + verify(search_interpolation, succ_keys, n) + verify(search_interpolation, fail_keys, nfail);
        printf("Verification (binary, interpolation): %s\n\n", bad == 0 ? "all results correct" : "MISMATCH FOUND");
    }

    /* 2. 실험 1: 이진 탐색 vs 보간 탐색 */
    {
        CmpAvg cb_s, ci_s, cb_f, ci_f;
        double tb_s, ti_s, tb_f, ti_f;
        int *loc_b = (int *)malloc(sizeof(int) * n);
        int *loc_i = (int *)malloc(sizeof(int) * n);
        double sum_b[3] = {0}, sum_i[3] = {0};
        int cnt_r[3] = {0};
        const char *rname[3] = { "Low   (total < mean - sd)", "Middle (mean +- sd)", "High  (total > mean + sd)" };

        cb_s = measure_cmp(search_binary, succ_keys, n, loc_b);
        ci_s = measure_cmp(search_interpolation, succ_keys, n, loc_i);
        cb_f = measure_cmp(search_binary, fail_keys, nfail, NULL);
        ci_f = measure_cmp(search_interpolation, fail_keys, nfail, NULL);
        tb_s = mean_time(search_binary, succ_keys, n, reps_succ, trials);
        ti_s = mean_time(search_interpolation, succ_keys, n, reps_succ, trials);
        tb_f = mean_time(search_binary, fail_keys, nfail, reps_fail, trials);
        ti_f = mean_time(search_interpolation, fail_keys, nfail, reps_fail, trials);

        printf("[Experiment 1] 성공 검색: 학생 %d명의 총점을 한 번씩 검색 (시간은 %d회 반복 x %d번 측정의 평균)\n", n, reps_succ, trials);
        printf("Method                 Avg.Comparisons    Avg.Time(ns)\n");
        printf("------------------------------------------------------\n");
        printf("Binary Search          %12.2f %14.1f\n", cb_s.total, tb_s);
        printf("Interpolation Search   %12.2f %14.1f\n\n", ci_s.total, ti_s);
        printf("  (비교 횟수 구성)  찾기 + 같은 총점 수집\n");
        printf("  Binary Search        : %6.2f + %6.2f\n", cb_s.loc, cb_s.col);
        printf("  Interpolation Search : %6.2f + %6.2f\n\n", ci_s.loc, ci_s.col);

        printf("[Experiment 1] 실패 검색: 데이터에 없는 총점 %d개 (시간은 %d회 반복 x %d번 측정의 평균)\n", nfail, reps_fail, trials);
        printf("Method                 Avg.Comparisons    Avg.Time(ns)\n");
        printf("------------------------------------------------------\n");
        printf("Binary Search          %12.2f %14.1f\n", cb_f.total, tb_f);
        printf("Interpolation Search   %12.2f %14.1f\n\n", ci_f.total, ti_f);

        /* 총점 구간별 "찾기" 비교 횟수 (학생 수 가중): 분포 모양의 영향을 보기 위함 */
        for (i = 0; i < n; i++) {
            int r = (succ_keys[i] < mean - sd) ? 0 : (succ_keys[i] > mean + sd) ? 2 : 1;
            sum_b[r] += loc_b[i];
            sum_i[r] += loc_i[i];
            cnt_r[r]++;
        }
        printf("[Experiment 1] 총점 구간별 \"찾기\" 평균 비교 횟수 (성공 검색, 수집 단계 제외)\n");
        printf("Region                      Students   Binary   Interpolation\n");
        printf("--------------------------------------------------------------\n");
        for (k = 0; k < 3; k++)
            if (cnt_r[k] > 0)
                printf("%-27s %8d %8.2f %10.2f\n", rname[k], cnt_r[k], sum_b[k] / cnt_r[k], sum_i[k] / cnt_r[k]);
        printf("\n");
        free(loc_b);
        free(loc_i);
    }

    /* 3. 실험 2: 색인표 크기 m에 따른 색인 검색 */
    {
        double best_cmp = 1e30, best_time = 1e30;
        int best_m_cmp = 0, best_m_time = 0, all_ok = 1;
        IndexEntry *tab_buf = (IndexEntry *)malloc(sizeof(IndexEntry) * n);

        printf("[Experiment 2] 색인 검색: 성공 검색 키는 위와 같은 학생 %d명의 총점 (시간은 %d회 반복 x %d번 측정의 평균)\n", n, reps_succ, trials / 2 + 1);
        printf("%6s %8s | %10s %9s %9s %9s | %10s %10s %10s | %11s %10s | %9s\n",
               "m", "BlockSz", "Avg.Cmp", "Index", "Block", "Collect", "Avg.T(ns)", "IndexT", "Blk+ColT", "Build(ns)", "Mem(B)", "Fail.Cmp");
        printf("---------------------------------------------------------------------------------------------------------------------------\n");

        for (k = 0; k < num_m; k++) {
            int m = m_list[k];
            CmpAvg cs, cf;
            double t_total, t_idx, t_build, t0;
            int builds, b;

            if (m > n)
                continue;
            g_tab = tab_buf;
            g_m = m;
            build_index(g_tab, m);

            if (verify(search_index, succ_keys, n) + verify(search_index, fail_keys, nfail) != 0)
                all_ok = 0;

            cs = measure_cmp(search_index, succ_keys, n, NULL);
            cf = measure_cmp(search_index, fail_keys, nfail, NULL);
            t_total = mean_time(search_index, succ_keys, n, reps_succ, trials / 2 + 1);
            t_idx = mean_time(search_index_only, succ_keys, n, reps_succ, trials / 2 + 1);

            /* 색인표 생성 시간: 같은 크기의 색인표를 여러 번 만들어 평균 (검색 비용과 분리) */
            builds = 2000000 / (m + 1) + 1;
            t0 = now_ns();
            for (b = 0; b < builds; b++) {
                build_index(g_tab, m);
                g_sink += g_tab[0].max;
            }
            t_build = (now_ns() - t0) / builds;

            printf("%6d %8d | %10.2f %9.2f %9.2f %9.2f | %10.1f %10.1f %10.1f | %11.1f %10d | %9.2f\n",
                   m, (n + m - 1) / m, cs.total, cs.idx, cs.blk, cs.col,
                   t_total, t_idx, t_total - t_idx, t_build, (int)(sizeof(IndexEntry) * m), cf.total);

            if (cs.total < best_cmp) { best_cmp = cs.total; best_m_cmp = m; }
            if (t_total < best_time) { best_time = t_total; best_m_time = m; }
        }
        printf("\nIndex Verification: %s\n", all_ok ? "all results correct" : "MISMATCH FOUND");
        printf("Best Index Size (fewest comparisons): %d (%.2f comparisons)\n", best_m_cmp, best_cmp);
        printf("Best Index Size (shortest time)     : %d (%.1f ns)\n", best_m_time, best_time);
        printf("(참고) sqrt(n) = %.1f\n", sqrt((double)n));
        free(tab_buf);
    }

    free(tot_file);
    free(a);
    free(succ_keys);
    free(fail_keys);
    free(truth_first);
    free(truth_cnt);
    return 0;
}