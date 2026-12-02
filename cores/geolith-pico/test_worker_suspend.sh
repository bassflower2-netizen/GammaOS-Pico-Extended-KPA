#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/include/kernel" "$work/include/platform"
# Keep the production board API without adding LK's libc headers to a host
# compiler's search path (LK stdio is not the host stdio used by this test).
cp include/platform/ayaneo_volume_input.h "$work/include/platform/"
cat > "$work/include/kernel/thread.h" <<'H'
#include <stdbool.h>
typedef struct thread thread_t;
typedef int (*thread_start_routine)(void *);
#define DEFAULT_PRIORITY 16
void enter_critical_section(void);
void exit_critical_section(void);
thread_t *thread_create_on_stack(const char *,thread_start_routine,void *,int,void *,unsigned);
thread_t *thread_create(const char *,thread_start_routine,void *,int,unsigned);
void thread_resume(thread_t *);
H
cat > "$work/include/kernel/event.h" <<'H'
typedef struct { int state; } event_t;
#define EVENT_FLAG_AUTOUNSIGNAL 1
void event_init(event_t *,bool,unsigned);
void event_wait(event_t *);
void event_signal(event_t *,bool);
H
"${CC:-cc}" -std=c99 -O2 -Wall -Wextra -Werror -DKONKR_KPA \
    -ffunction-sections -fdata-sections -I"$work/include" \
    cores/geolith-pico/worker_suspend_test.c -Wl,--gc-sections -o "$work/worker-test"
"$work/worker-test"
