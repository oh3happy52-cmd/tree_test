/*
 * 과제 18: 해시 함수와 해시 테이블의 성능 비교
 *  - 학번(ID)을 키로 하는 해시 테이블: m개 버킷 x 버킷당 s개 슬롯, 선형 조사법(개방 주소법)
 *  - [실험 1] 제산법에서 m이 소수(101)일 때와 아닐 때(100)의 충돌 횟수
 *  - [실험 2] 제산법 / 중간 제곱법 / 폴딩법의 버킷 분포, 충돌 횟수, 최대 탐사 길이
 *  - [실험 3] 해시 검색 vs 이진 탐색 반복 검색 시간
 *
 * 선형 조사: 슬롯을 0 ~ m*s-1 한 줄로 보고, 시작 위치(= 해시값 * s)부터 한 칸씩 확인한다.
 *            테이블 끝에 도달하면 0번 슬롯으로 돌아간다. 검색도 같은 순서로 확인한다.
 * 충돌 횟수: 삽입 중 이미 다른 키가 저장된 슬롯을 만난 횟수(총합)
 * 탐사 길이: 한 번의 삽입에서 확인한 슬롯 수 (비어 있는 슬롯을 찾아 저장한 칸까지 센다)
 *
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define MAX_STUDENTS 1000
#define NAME_LEN 64
#define LINE_LEN 256

typedef struct {
    int id;
    char name[NAME_LEN];
    char gender;
    int korean, english, math, total;
} Student;

static Student g_stu[MAX_STUDENTS];
static int g_n = 0;

static void trim_newline(char *s)
{
    size_t len = strlen(s);
    while (len > 0 && (s[len - 1] == '\n' || s[len - 1] == '\r'))
        s[--len] = '\0';
}

static void read_csv(const char *filename)
{
    FILE *fp = fopen(filename, "r");
    char line[LINE_LEN];
    int line_no = 1;

    if (fp == NULL) {
        fprintf(stderr, "파일을 열 수 없습니다: %s\n", filename);
        exit(1);
    }
    if (fgets(line, sizeof(line), fp) == NULL) {      /* 헤더 건너뛰기 */
        fprintf(stderr, "빈 파일입니다\n");
        exit(1);
    }
    while (g_n < MAX_STUDENTS && fgets(line, sizeof(line), fp) != NULL) {
        Student s;
        line_no++;
        trim_newline(line);
        if (line[0] == '\0')
            continue;
        if (sscanf(line, "%d,%63[^,],%c,%d,%d,%d",
                   &s.id, s.name, &s.gender, &s.korean, &s.english, &s.math) != 6) {
            fprintf(stderr, "%d번째 줄 형식 오류, 건너뜀: %s\n", line_no, line);
            continue;
        }
        s.total = s.korean + s.english + s.math;
        g_stu[g_n++] = s;
    }
    fclose(fp);
}

/* ---------------- 해시 함수 (결과는 항상 0 ~ m-1) ---------------- */

/* 제산법: H(id) = id mod m */
static int hash_division(int key, int m)
{
    return key % m;
}

/*
 * 중간 제곱법: 키(6자리)를 제곱하면 11자리 수가 된다(예: 100141^2 = 10028219881).
 * 오른쪽 4자리를 버리고 그 다음 4자리(가운데 부분)를 꺼낸 뒤 m으로 나눈 나머지를 쓴다.
 *   mid = (key^2 / 10^4) mod 10^4,   H = mid mod m
 */
static int hash_midsquare(int key, int m)
{
    unsigned long long sq = (unsigned long long)key * (unsigned long long)key;
    int mid = (int)((sq / 10000ULL) % 10000ULL);
    return mid % m;
}

/*
 * 폴딩법(이동 폴딩): 키(6자리)를 오른쪽부터 2자리씩 3조각으로 나누어 더한 뒤 m으로 나눈 나머지를 쓴다.
 *   예: 100141 -> 10 | 01 | 41 -> 10 + 01 + 41 = 52,   H = 52 mod m
 */
static int hash_folding(int key, int m)
{
    int sum = 0;
    while (key > 0) {
        sum += key % 100;
        key /= 100;
    }
    return sum % m;
}

typedef int (*hash_fn)(int key, int m);

/* ---------------- 해시 테이블 ---------------- */
typedef struct {
    int m, s, cap;
    int *slot;            /* 학생 번호(g_stu의 인덱스), 비어 있으면 -1 */
    hash_fn h;
} HashTable;

typedef struct {
    int collisions;       /* 삽입 중 다른 키가 저장된 슬롯을 만난 총횟수 */
    int max_probe;        /* 한 번의 삽입에서 확인한 슬롯 수의 최댓값 */
    int total_probe;      /* 모든 삽입의 탐사 길이 합 */
    int failed;           /* 저장 실패 수 (테이블이 가득 찬 경우) */
} InsertStat;

static void table_init(HashTable *t, int m, int s, hash_fn h)
{
    int i;
    t->m = m;
    t->s = s;
    t->cap = m * s;
    t->h = h;
    t->slot = (int *)malloc(sizeof(int) * t->cap);
    if (t->slot == NULL) {
        fprintf(stderr, "메모리 할당 실패\n");
        exit(1);
    }
    for (i = 0; i < t->cap; i++)
        t->slot[i] = -1;
}

static void table_free(HashTable *t)
{
    free(t->slot);
    t->slot = NULL;
}

/* idx번 학생을 삽입. 확인한 슬롯 수를 돌려준다. (가득 차서 못 넣으면 -1) */
static int table_insert(HashTable *t, int idx, InsertStat *st)
{
    int start = t->h(g_stu[idx].id, t->m) * t->s;
    int p;
    for (p = 0; p < t->cap; p++) {
        int pos = (start + p) % t->cap;
        if (t->slot[pos] < 0) {
            t->slot[pos] = idx;
            st->total_probe += p + 1;
            if (p + 1 > st->max_probe)
                st->max_probe = p + 1;
            return p + 1;
        }
        st->collisions++;
    }
    st->failed++;
    return -1;
}

/* 검색: 같은 탐사 순서로 확인. 찾으면 학생 인덱스, 없으면 -1. probes에 확인한 슬롯 수를 저장 */
static int table_search(const HashTable *t, int key, int *probes)
{
    int start = t->h(key, t->m) * t->s;
    int p;
    for (p = 0; p < t->cap; p++) {
        int pos = (start + p) % t->cap;
        if (t->slot[pos] < 0) {
            *probes = p + 1;
            return -1;
        }
        if (g_stu[t->slot[pos]].id == key) {
            *probes = p + 1;
            return t->slot[pos];
        }
    }
    *probes = t->cap;
    return -1;
}

/* 같은 데이터를 같은 순서(파일 순서)로 삽입 */
static InsertStat build_table(HashTable *t, int m, int s, hash_fn h)
{
    InsertStat st = {0, 0, 0, 0};
    int i;
    table_init(t, m, s, h);
    for (i = 0; i < g_n; i++)
        table_insert(t, i, &st);
    return st;
}

/* 해시값(시작 버킷)별 키 개수 */
static void bucket_counts(hash_fn h, int m, int *cnt)
{
    int i;
    for (i = 0; i < m; i++)
        cnt[i] = 0;
    for (i = 0; i < g_n; i++)
        cnt[h(g_stu[i].id, m)]++;
}

static void print_bucket_counts(const char *name, hash_fn h, int m, int s)
{
    int *cnt = (int *)calloc(m, sizeof(int));
    int hist[64] = {0}, used = 0, maxc = 0, over = 0, i;

    bucket_counts(h, m, cnt);
    for (i = 0; i < m; i++) {
        if (cnt[i] > 0) used++;
        if (cnt[i] > maxc) maxc = cnt[i];
        if (cnt[i] > s) over++;
        if (cnt[i] < 64) hist[cnt[i]]++;
    }
    printf("  %s: 사용된 버킷 %d/%d, 버킷당 최대 키 수 %d, 키 수가 s(=%d)를 넘는 버킷 %d개\n", name, used, m, maxc, s, over);
    printf("    버킷당 키 수 분포표 (키 수 : 버킷 수):");
    for (i = 0; i <= maxc; i++)
        printf("  %d:%d", i, hist[i]);
    printf("\n    버킷별 키 개수 (버킷 0부터, 10개씩 한 줄)\n");
    for (i = 0; i < m; i++) {
        if (i % 10 == 0)
            printf("    %3d~%3d :", i, (i + 9 < m - 1) ? i + 9 : m - 1);
        printf(" %d", cnt[i]);
        if (i % 10 == 9 || i == m - 1)
            printf("\n");
    }
    free(cnt);
}

/* ---------------- 이진 탐색 ---------------- */
static int g_sorted[MAX_STUDENTS];     /* 학번 오름차순 */

static int cmp_int(const void *a, const void *b)
{
    int x = *(const int *)a, y = *(const int *)b;
    return (x > y) - (x < y);
}

static int binary_search(const int *a, int n, int key, int *compares)
{
    int lo = 0, hi = n - 1, c = 0;
    while (lo <= hi) {
        int mid = lo + (hi - lo) / 2;
        c++;
        if (a[mid] == key) {
            *compares = c;
            return mid;
        }
        if (a[mid] < key) lo = mid + 1;
        else hi = mid - 1;
    }
    *compares = c;
    return -1;
}

/* ---------------- 시간 측정 ---------------- */
static double now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1e9 + ts.tv_nsec;
}

static volatile int g_key_src;                 /* 컴파일러가 반복을 합쳐 버리지 못하게 막는 용도 */
static volatile long long g_sink;
static HashTable g_hash_for_time;

static int hash_search_once(int key)
{
    int pr;
    return table_search(&g_hash_for_time, key, &pr);
}

static int binary_search_once(int key)
{
    int c;
    return binary_search(g_sorted, g_n, key, &c);
}

static double run_timing(int (*f)(int), int key, long long reps, int trials, double *best_total_ns)
{
    double sum = 0.0, best = 1e30;
    int t;
    long long r, acc;
    for (t = 0; t < trials; t++) {
        double t0, t1;
        acc = 0;
        g_key_src = key;
        t0 = now_ns();
        for (r = 0; r < reps; r++)
            acc += f(g_key_src);
        t1 = now_ns();
        g_sink += acc;
        sum += t1 - t0;
        if (t1 - t0 < best) best = t1 - t0;
    }
    *best_total_ns = best;
    return sum / trials;            /* 반복 reps번의 총 시간(ns) 평균 */
}

int main(int argc, char *argv[])
{
    const char *filename = (argc >= 2) ? argv[1] : "dataset_id_ascending100_sampled.csv";
    const int M_PRIME = 101, M_NONPRIME = 100, S = 2;
    HashTable t;
    InsertStat st;
    int i;

    read_csv(filename);
    if (g_n == 0) {
        printf("데이터가 없습니다.\n");
        return 1;
    }
    printf("Input File : %s\n", filename);
    printf("Students   : %d (ID %d ~ %d)\n\n", g_n, g_stu[0].id, g_stu[g_n - 1].id);

    /* ---------------- 실험 1 ---------------- */
    printf("[Experiment 1] Prime vs Non-Prime (Division Method, Linear Probing)\n\n");
    printf("%-5s %-5s %-10s %-10s %-10s %-10s\n", "m", "s", "Capacity", "Collisions", "MaxProbe", "AvgProbe");
    printf("---------------------------------------------------\n");
    {
        int ms[2] = { M_PRIME, M_NONPRIME };
        for (i = 0; i < 2; i++) {
            st = build_table(&t, ms[i], S, hash_division);
            printf("%-5d %-5d %-10d %-10d %-10d %-10.2f\n", ms[i], S, ms[i] * S, st.collisions, st.max_probe,
                   (double)st.total_probe / g_n);
            table_free(&t);
        }
    }
    printf("\n  버킷 분포 (해시값 = 시작 버킷 기준)\n");
    print_bucket_counts("m=101 (Prime)    ", hash_division, M_PRIME, S);
    print_bucket_counts("m=100 (Non-Prime)", hash_division, M_NONPRIME, S);
    printf("\n");

    /* ---------------- 실험 2 ---------------- */
    {
        const char *names[3] = { "Division", "Mid-Square", "Folding" };
        hash_fn fns[3] = { hash_division, hash_midsquare, hash_folding };
        printf("[Experiment 2] Hash Functions (m = %d, s = %d, Capacity = %d)\n\n", M_PRIME, S, M_PRIME * S);
        printf("%-12s %-12s %-18s %-10s\n", "Method", "Collisions", "Max Probe Length", "AvgProbe");
        printf("------------------------------------------------------\n");
        for (i = 0; i < 3; i++) {
            st = build_table(&t, M_PRIME, S, fns[i]);
            printf("%-12s %-12d %-18d %-10.2f\n", names[i], st.collisions, st.max_probe, (double)st.total_probe / g_n);
            table_free(&t);
        }
        printf("\nBucket key distribution (m = %d)\n", M_PRIME);
        for (i = 0; i < 3; i++)
            print_bucket_counts(names[i], fns[i], M_PRIME, S);
        printf("\n");
    }

    /* ---------------- 실험 3 ---------------- */
    {
        const long long REPS = 20000000LL;
        const int TRIALS = 5;
        int ids_sorted_idx, key, pr, cmps, found, k;
        double tot_h, tot_b, best_h, best_b;
        double sum_hp = 0, sum_bc = 0;

        for (k = 0; k < g_n; k++)
            g_sorted[k] = g_stu[k].id;
        qsort(g_sorted, g_n, sizeof(int), cmp_int);          /* 최초 정렬 (시간 측정 제외) */
        st = build_table(&g_hash_for_time, M_PRIME, S, hash_division);   /* 해시 테이블 구축 (시간 측정 제외) */

        srand(2026);
        ids_sorted_idx = rand() % g_n;
        key = g_stu[ids_sorted_idx].id;                      /* 임의로 하나 선택 */

        found = table_search(&g_hash_for_time, key, &pr);
        printf("[Experiment 3] Search Performance\n\n");
        printf("Selected Key : %d (hash search: %d slot(s) checked", key, pr);
        binary_search(g_sorted, g_n, key, &cmps);
        printf(", binary search: %d comparison(s))\n", cmps);
        printf("Found        : %s, 국어 %d, 영어 %d, 수학 %d, 총점 %d\n", g_stu[found].name, g_stu[found].korean,
               g_stu[found].english, g_stu[found].math, g_stu[found].total);
        printf("Searches : %lld (each method, %d trials averaged)\n\n", REPS, TRIALS);

        tot_h = run_timing(hash_search_once, key, REPS, TRIALS, &best_h);
        tot_b = run_timing(binary_search_once, key, REPS, TRIALS, &best_b);

        printf("%-16s %-18s %-14s\n", "Method", "Total Time(ms)", "Average Time(ns)");
        printf("---------------------------------------------------\n");
        printf("%-16s %-18.2f %-14.2f\n", "Hash Search", tot_h / 1e6, tot_h / REPS);
        printf("%-16s %-18.2f %-14.2f\n", "Binary Search", tot_b / 1e6, tot_b / REPS);
        printf("\n  (참고) 최소 총 시간: Hash %.2f ms, Binary %.2f ms\n", best_h / 1e6, best_b / 1e6);

        /* 참고: 선택한 학번 하나가 아닌 100명 전체에 대한 평균 확인 횟수 */
        for (k = 0; k < g_n; k++) {
            table_search(&g_hash_for_time, g_stu[k].id, &pr);
            sum_hp += pr;
            binary_search(g_sorted, g_n, g_stu[k].id, &cmps);
            sum_bc += cmps;
        }
        printf("  (참고) 100명 전체를 한 번씩 검색했을 때 평균 확인 횟수: Hash %.2f 슬롯, Binary %.2f 비교\n",
               sum_hp / g_n, sum_bc / g_n);
        table_free(&g_hash_for_time);
    }
    return 0;
}