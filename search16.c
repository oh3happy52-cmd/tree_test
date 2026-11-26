/*
 * 과제 16: 순차 탐색과 이진 탐색의 성능 비교
 *  - CSV(학번, 이름, 성별, 국어, 영어, 수학)를 읽어 배열에 저장
 *  - [1] 순차 탐색: 정렬하지 않은 원본 배열을 처음부터 끝까지 이름 비교
 *  - [2] 퀵 정렬 + 이진 탐색: 복사본을 이름 오름차순으로 퀵 정렬한 뒤 이진 탐색
 *  - 검색 횟수 K에 따라 두 방법의 총 비교 횟수를 비교
 *
 * 비교 횟수 기준: 이름 비교 함수(name_cmp) 1번 호출 = 1회
 *  - 순차 탐색 총합 = K번 검색 동안의 이름 비교 수
 *  - 이진 탐색 총합 = 퀵 정렬 이름 비교 수(1번만) + K번 이진 탐색 이름 비교 수
 *                    (동명이인 확인을 위한 추가 비교 포함)
 *
 * 사용법: ./search16 [CSV 파일 이름]   (생략하면 dataset_id_ascending_1.csv)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define NAME_LEN 32
#define LINE_LEN 256
#define MAX_K 5000          /* 최대 검색 횟수 */
#define SHOW_RESULTS 5      /* 검색 결과를 화면에 출력할 검색 개수 */

typedef struct {
    int id;
    char name[NAME_LEN];
    char gender;
    int korean, english, math, total;
} Student;

static long long cmp_count = 0;     /* 이름 비교 횟수 */

/* 이름 비교: 호출 1번 = 비교 1회. 두 방법이 같은 기준(strcmp, 바이트 사전순)을 사용 */
static int name_cmp(const char *a, const char *b)
{
    cmp_count++;
    return strcmp(a, b);
}

/*
 * 퀵 정렬용 비교: 이름이 같으면 학번으로 순서를 정함
 *  - 동명이인이 학번 순으로 놓여서 순차 탐색과 같은 순서로 출력됨
 *  - 학번 비교는 이름 비교가 아니므로 횟수에 넣지 않음 (이름 비교 1회만 셈)
 */
static int student_cmp(const Student *a, const Student *b)
{
    int c = name_cmp(a->name, b->name);
    if (c != 0)
        return c;
    return (a->id > b->id) - (a->id < b->id);
}

static void swap_student(Student *a, Student *b)
{
    Student t = *a;
    *a = *b;
    *b = t;
}

/* ---------------- CSV 읽기 ---------------- */
static void trim_newline(char *s)
{
    size_t len = strlen(s);
    while (len > 0 && (s[len - 1] == '\n' || s[len - 1] == '\r'))
        s[--len] = '\0';
}

static Student *read_csv(const char *filename, int *out_n)
{
    FILE *fp = fopen(filename, "r");
    char line[LINE_LEN];
    Student *list;
    int n = 0, capacity = 1024, line_no = 1;

    if (fp == NULL) {
        fprintf(stderr, "파일을 열 수 없습니다: %s\n", filename);
        exit(1);
    }

    list = (Student *)malloc(sizeof(Student) * capacity);
    if (list == NULL) {
        fprintf(stderr, "메모리 할당 실패\n");
        exit(1);
    }

    fgets(line, sizeof(line), fp);      /* 첫 줄(헤더) 건너뛰기 */

    while (fgets(line, sizeof(line), fp) != NULL) {
        Student s;
        line_no++;
        trim_newline(line);
        if (line[0] == '\0')
            continue;

        if (sscanf(line, "%d,%31[^,],%c,%d,%d,%d",
                   &s.id, s.name, &s.gender, &s.korean, &s.english, &s.math) != 6) {
            fprintf(stderr, "%d번째 줄 형식 오류, 건너뜀: %s\n", line_no, line);
            continue;
        }
        s.total = s.korean + s.english + s.math;

        if (n == capacity) {
            Student *bigger;
            capacity *= 2;
            bigger = (Student *)realloc(list, sizeof(Student) * capacity);
            if (bigger == NULL) {
                fprintf(stderr, "메모리 할당 실패\n");
                exit(1);
            }
            list = bigger;
        }
        list[n++] = s;
    }

    fclose(fp);
    *out_n = n;
    return list;
}

/* ---------------- 퀵 정렬 (이름 오름차순, Median-of-Three) ---------------- */
static int median_of_three(Student list[], int left, int right)
{
    int mid = (left + right) / 2;

    if (student_cmp(&list[left], &list[mid]) < 0) {
        if (student_cmp(&list[mid], &list[right]) < 0)
            return mid;
        else if (student_cmp(&list[left], &list[right]) < 0)
            return right;
        else
            return left;
    } else {
        if (student_cmp(&list[left], &list[right]) < 0)
            return left;
        else if (student_cmp(&list[mid], &list[right]) < 0)
            return right;
        else
            return mid;
    }
}

static int partition(Student list[], int left, int right)
{
    Student pivot = list[left];
    int low = left, high = right + 1;

    do {
        do {
            low++;
        } while (low <= right && student_cmp(&list[low], &pivot) < 0);

        do {
            high--;
        } while (high >= left && student_cmp(&list[high], &pivot) > 0);

        if (low < high)
            swap_student(&list[low], &list[high]);
    } while (low < high);

    swap_student(&list[left], &list[high]);
    return high;
}

static void quick_sort(Student list[], int left, int right)
{
    if (left < right) {
        int p = median_of_three(list, left, right);
        int q;
        if (p != left)
            swap_student(&list[left], &list[p]);
        q = partition(list, left, right);
        quick_sort(list, left, q - 1);
        quick_sort(list, q + 1, right);
    }
}

/* ---------------- 탐색 ---------------- */

/*
 * 순차 탐색: 동명이인을 모두 찾아야 하므로 처음부터 끝까지 비교
 * 찾은 학생의 위치를 found[]에 저장하고 개수를 반환
 */
static int sequential_search(const Student list[], int n, const char *name, int found[])
{
    int i, cnt = 0;
    for (i = 0; i < n; i++) {
        if (name_cmp(list[i].name, name) == 0)
            found[cnt++] = i;
    }
    return cnt;
}

/*
 * 이진 탐색: name과 같거나 큰 이름이 처음 나오는 위치(lower bound)를 찾은 뒤,
 * 그 위치부터 같은 이름이 끝날 때까지 오른쪽으로 확인 (동명이인 확인 비교 포함)
 * 찾은 학생의 위치를 found[]에 저장하고 개수를 반환
 */
static int binary_search(const Student list[], int n, const char *name, int found[])
{
    int lo = 0, hi = n, mid, cnt = 0, i;

    while (lo < hi) {
        mid = lo + (hi - lo) / 2;
        if (name_cmp(list[mid].name, name) < 0)
            lo = mid + 1;
        else
            hi = mid;
    }

    /* lo부터 같은 이름이 이어지는 동안 모두 수집 (다른 이름이 나오는 1회 비교도 포함) */
    for (i = lo; i < n; i++) {
        if (name_cmp(list[i].name, name) != 0)
            break;
        found[cnt++] = i;
    }
    return cnt;
}

static void print_student(const Student *s)
{
    printf("ID      : %d\n", s->id);
    printf("Name    : %s\n", s->name);
    printf("Korean  : %d\n", s->korean);
    printf("English : %d\n", s->english);
    printf("Math    : %d\n", s->math);
    printf("Total   : %d\n", s->total);
}

/* ---------------- 검색 이름 목록 만들기 ---------------- */
static void make_search_names(const Student list[], int n, char names[][NAME_LEN], int k_max)
{
    int i;

    /* 처음 몇 개는 설명용으로 고정: 일반 이름, 동명이인이 많은 이름, 없는 이름 */
    strcpy(names[0], list[0].name);          /* 첫 번째 학생 이름 */
    strcpy(names[1], "Ryan");                /* 동명이인 예시 */
    strcpy(names[2], "Unknown0000");         /* 존재하지 않는 이름 */

    /* 나머지: 80%는 실제 학생 이름, 20%는 존재하지 않는 이름 */
    for (i = 3; i < k_max; i++) {
        if (rand() % 5 == 0)
            sprintf(names[i], "Unknown%04d", i);
        else
            strcpy(names[i], list[rand() % n].name);
    }
}

int main(int argc, char *argv[])
{
    const char *filename = (argc >= 2) ? argv[1] : "dataset_id_ascending_1.csv";
    int k_points[] = { 1, 5, 10, 15, 16, 17, 18, 19, 20, 25, 30, 50, 100, 200, 500, 1000, 2000, 5000 };
    int num_points = sizeof(k_points) / sizeof(k_points[0]);

    Student *original, *sorted;
    static char names[MAX_K][NAME_LEN];
    static long long seq_cost[MAX_K], bin_cost[MAX_K];   /* 검색 1번당 비교 수 */
    int *found_seq, *found_bin;
    int n, i, j, p, cnt_seq, cnt_bin, all_match = 1, crossover = -1;
    long long sort_cmp, seq_total = 0, bin_total = 0;

    /* 1) CSV 읽기 */
    original = read_csv(filename, &n);
    if (n == 0) {
        printf("데이터가 없습니다.\n");
        return 1;
    }
    printf("입력 파일 : %s\n", filename);
    printf("학생 수   : %d명\n\n", n);

    sorted = (Student *)malloc(sizeof(Student) * n);
    found_seq = (int *)malloc(sizeof(int) * n);
    found_bin = (int *)malloc(sizeof(int) * n);
    if (sorted == NULL || found_seq == NULL || found_bin == NULL) {
        fprintf(stderr, "메모리 할당 실패\n");
        return 1;
    }

    /* 2) 복사본을 이름 오름차순으로 퀵 정렬 (비교 횟수 측정) */
    for (i = 0; i < n; i++)
        sorted[i] = original[i];
    cmp_count = 0;
    quick_sort(sorted, 0, n - 1);
    sort_cmp = cmp_count;

    for (i = 1; i < n; i++) {     /* 정렬 확인 (비교 횟수에서 제외: strcmp 직접 사용) */
        if (strcmp(sorted[i - 1].name, sorted[i].name) > 0) {
            fprintf(stderr, "정렬 오류\n");
            return 1;
        }
    }

    /* 3) 검색 이름 목록 (K가 커지면 앞의 목록 뒤에 새 검색이 추가되는 방식) */
    srand(2026);   /* 실행할 때마다 같은 검색 목록이 나오도록 고정 */
    make_search_names(original, n, names, MAX_K);

    /* 4) 검색마다 두 방법의 비교 수를 측정하고, 결과가 같은지 확인 */
    printf("Search Result (앞의 %d개 검색)\n", SHOW_RESULTS);
    printf("======================================\n");

    for (i = 0; i < MAX_K; i++) {
        cmp_count = 0;
        cnt_seq = sequential_search(original, n, names[i], found_seq);
        seq_cost[i] = cmp_count;

        cmp_count = 0;
        cnt_bin = binary_search(sorted, n, names[i], found_bin);
        bin_cost[i] = cmp_count;

        /* 두 방법의 결과가 같은지 확인 (같은 학생들이 같은 순서로) */
        if (cnt_seq != cnt_bin) {
            all_match = 0;
        } else {
            for (j = 0; j < cnt_seq; j++)
                if (original[found_seq[j]].id != sorted[found_bin[j]].id)
                    all_match = 0;
        }

        if (i < SHOW_RESULTS) {
            printf("\n[검색 %d] \"%s\" -> %d명 (순차 비교 %lld회, 이진 비교 %lld회)\n",
                   i + 1, names[i], cnt_bin, seq_cost[i], bin_cost[i]);
            if (cnt_bin == 0) {
                printf("검색 결과 없음\n");
            } else {
                for (j = 0; j < cnt_bin; j++) {
                    printf("--------------------------\n");
                    print_student(&sorted[found_bin[j]]);
                }
            }
        }
    }

    /* 5) K에 따른 총 비교 횟수 */
    printf("\n======================================\n");
    printf("Comparison Results\n\n");
    printf("Quick Sort comparisons (최초 1회): %lld\n\n", sort_cmp);
    printf("K      Sequential     Quick + Binary   Winner\n");
    printf("------------------------------------------------\n");

    p = 0;
    for (i = 0; i < MAX_K; i++) {
        seq_total += seq_cost[i];
        bin_total += bin_cost[i];

        if (crossover < 0 && bin_total + sort_cmp < seq_total)
            crossover = i + 1;      /* 처음으로 이진 탐색이 유리해진 K */

        if (p < num_points && k_points[p] == i + 1) {
            printf("%-6d %-14lld %-16lld %s\n", i + 1, seq_total, sort_cmp + bin_total,
                   (sort_cmp + bin_total < seq_total) ? "Binary" : "Sequential");
            p++;
        }
    }

    printf("\n검색 1회 평균 비교 수 : 순차 %.1f회, 이진 %.1f회\n",
           (double)seq_total / MAX_K, (double)bin_total / MAX_K);
    if (crossover > 0)
        printf("역전 지점           : K = %d 부터 Quick + Binary가 더 적음\n", crossover);
    else
        printf("역전 지점           : K = %d 까지 역전 없음\n", MAX_K);
    printf("검색 결과 일치 여부  : %s (K = %d개 검색 모두 확인)\n",
           all_match ? "모두 일치" : "불일치 있음", MAX_K);

    free(original);
    free(sorted);
    free(found_seq);
    free(found_bin);
    return 0;
}