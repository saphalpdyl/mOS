/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "test_common.h"

#ifdef __SANITIZE_ADDRESS__
#include <sanitizer/lsan_interface.h>
#endif

extern const struct mtest __start_mtests[] // NOLINT(bugprone-reserved-identifier)
	__attribute__((weak));
extern const struct mtest __stop_mtests[] // NOLINT(bugprone-reserved-identifier)
	__attribute__((weak));

static int max_int(int a, int b)
{
	if (a > b)
		return a;

	return b;
}

static void print_border(const int *widths, int n_cols)
{
	for (int c = 0; c < n_cols; c++) {
		printf("+");
		for (int i = 0; i < widths[c] + 2; i++)
			printf("-");
	}
	printf("+\n");
}

static int selected(const struct mtest *t, const char *filter)
{
	return !filter || strstr(t->test_name, filter) || strstr(t->group, filter);
}

/* Optional argv[1]: only run tests whose name or file contains it */
int main(int argc, char **argv)
{
	const char *filter = NULL;
	if (argc > 1 && argv[1][0] != '\0')
		filter = argv[1];

	int n_all = (int)(__stop_mtests - __start_mtests);
	const struct mtest **tests = calloc(n_all ? n_all : 1, sizeof(*tests));
	if (!tests) {
		fprintf(stderr, "out of memory\n");
		return 1;
	}

	int n_tests = 0;
	for (int i = 0; i < n_all; i++) {
		if (selected(&__start_mtests[i], filter))
			tests[n_tests++] = &__start_mtests[i];
	}

	if (n_tests == 0) {
		printf("no tests matched\n");
		free(tests);
		return filter ? 1 : 0;
	}

	int *test_failed = calloc(n_tests, sizeof(int));

	if (!test_failed) {
		fprintf(stderr, "out of memory\n");
		free(tests);
		return 1;
	}

	for (int i = 0; i < n_tests; i++) {
		int before = failures;

		/* Tag dataplane logs with the test that caused them */
		fflush(stdout);
		fprintf(stderr, "--- %s: %s\n", tests[i]->group, tests[i]->test_name);

		tests[i]->test_func();
#ifdef __SANITIZE_ADDRESS__
		__lsan_do_recoverable_leak_check();
#endif

		if (failures != before)
			test_failed[i] = 1;
	}

	int group_w = (int)strlen("GROUP");
	int test_w = (int)strlen("TEST");
	int result_w = (int)strlen("FAILED");

	for (int i = 0; i < n_tests; i++) {
		group_w = max_int(group_w, (int)strlen(tests[i]->group));
		test_w = max_int(test_w, (int)strlen(tests[i]->test_name));
	}

	int test_widths[] = {group_w, test_w, result_w};

	printf("\n");
	print_border(test_widths, 3);
	printf("| %-*s | %-*s | %-*s |\n", group_w, "GROUP", test_w, "TEST", result_w, "RESULT");
	print_border(test_widths, 3);

	for (int i = 0; i < n_tests; i++) {
		const struct mtest *t = tests[i];
		const char *group_cell = "";

		if (i == 0 || strcmp(t->group, tests[i - 1]->group) != 0) {
			if (i != 0)
				print_border(test_widths, 3);

			group_cell = t->group;
		}

		const char *result = "OK";

		if (test_failed[i])
			result = "FAILED";

		printf("| %-*s | %-*s | %-*s |\n", group_w, group_cell, test_w, t->test_name,
		       result_w, result);
	}

	print_border(test_widths, 3);

	int count_w = 6;
	int summary_widths[] = {group_w, count_w, count_w};
	int group_ok = 0;
	int group_failed = 0;
	int total_ok = 0;
	int total_failed = 0;

	printf("\n");
	print_border(summary_widths, 3);
	printf("| %-*s | %*s | %*s |\n", group_w, "GROUP", count_w, "OK", count_w, "FAILED");
	print_border(summary_widths, 3);

	for (int i = 0; i < n_tests; i++) {
		if (test_failed[i]) {
			group_failed++;
			total_failed++;
		} else {
			group_ok++;
			total_ok++;
		}

		int last_in_group = 0;

		if (i == n_tests - 1)
			last_in_group = 1;
		else if (strcmp(tests[i]->group, tests[i + 1]->group) != 0)
			last_in_group = 1;

		if (last_in_group) {
			printf("| %-*s | %*d | %*d |\n", group_w, tests[i]->group, count_w,
			       group_ok, count_w, group_failed);
			group_ok = 0;
			group_failed = 0;
		}
	}

	print_border(summary_widths, 3);
	printf("| %-*s | %*d | %*d |\n", group_w, "TOTAL", count_w, total_ok, count_w,
	       total_failed);
	print_border(summary_widths, 3);

	free(test_failed);
	free(tests);

	if (failures)
		fprintf(stderr, "\n%d check(s) failed\n", failures);

	return failures ? 1 : 0;
}
