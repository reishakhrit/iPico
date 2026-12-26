#!/bin/zsh
# White-box autotests (host, Mac): builds and runs firmware/tests/test_*.c without a model.
# Usage:  zsh tools/run_tests.sh        Exit code 0 — all passed. Prints one line per test; on failure, the tail of the output.
# A new test is added as a line in the TESTS list below: name | firmware sources separated by spaces [| extra cc flags].
# Extra flags (optional), for example hardware stubs: "-I firmware/tests/stubs".
cd "${0:A:h}/.." || exit 1
P=firmware
# Warnings are errors, and the tests run with AddressSanitizer and UndefinedBehaviorSanitizer (IPICO-159).
SAN="-Werror -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer"
OUT=${TMPDIR:-/tmp}/ipod_tests
mkdir -p $OUT
TESTS=(
  "test_iap|iap/iap.c iap/iap_general.c iap/iap_packet.c iap/iap_send.c"
  "test_rules|rules.c bootcfg.c iap/iap.c iap/iap_general.c iap/iap_packet.c iap/iap_send.c"
  "test_ams|ams.c"
  "test_volume|ams.c"
  "test_ext|iap/iap.c iap/iap_general.c iap/iap_packet.c iap/iap_send.c ext/ext.c ext/ext_remote.c ext/ext_reply.c ext/ext_send.c car_order.c ams.c"
  "test_car_order|car_order.c ams.c"
  "test_car_order_unsent|car_order.c ams.c"
  "test_ancs|ancs.c"
  "test_audio_ring|audio_ring.c"
  "test_ring_saturation|audio_ring.c"
  "test_gain|gain.c"
  "test_abs_volume|abs_volume.c"
  "test_vol_ramp|vol_ramp.c"
  "test_crashlog|crashlog.c|-I $P/tests/stubs"
  "test_loglevel|loglevel.c"
  "test_loglevel_golden|loglevel.c"
  "test_logline|logline.c"
  "test_anomaly|anomaly.c loglevel.c"
  "test_log|log.c loglevel.c logline.c|-I $P/tests/stubs"
  "test_acl_size|"
  "test_radio_wait|radio_wait.c"
  "test_crash_rule|crash_rule.c"
)
fail=0
for t in $TESTS; do
  name=${t%%|*}
  rest=${t#*|}
  srcs=(${=${rest%%|*}})
  extra=()
  [[ $rest == *\|* ]] && extra=(${=${rest#*|}})
  files=()
  for s in $srcs; do files+=($P/$s); done
  if ! cc -std=c11 -Wall -Wextra ${=SAN} -I $P -I $P/iap -I $P/ext $extra $files $P/tests/$name.c -o $OUT/$name > $OUT/$name.build 2>&1; then
    echo "FAIL  $name: does not build"; tail -5 $OUT/$name.build; fail=1; continue
  fi
  if $OUT/$name > $OUT/$name.log 2>&1; then
    echo "OK    $name ($(grep -c . $OUT/$name.log) output lines)"
  else
    echo "FAIL  $name"; grep -i "fail\|error" $OUT/$name.log | head -8; fail=1
  fi
done
# STAT summary test (IPICO-153): firmware STAT lines through tools/stat_summary.py.
if python3 tools/test_stat_summary.py > $OUT/test_stat_summary.log 2>&1; then
  echo "OK    test_stat_summary ($(grep -c . $OUT/test_stat_summary.log) output lines)"
else
  echo "FAIL  test_stat_summary"; head -20 $OUT/test_stat_summary.log; fail=1
fi
# blelog.py log file names and the second-client warning (IPICO-160); bleak is stubbed in the test.
if python3 tools/test_blelog_name.py > $OUT/test_blelog_name.log 2>&1; then
  echo "OK    test_blelog_name ($(grep -c . $OUT/test_blelog_name.log) output lines)"
else
  echo "FAIL  test_blelog_name"; head -20 $OUT/test_blelog_name.log; fail=1
fi
# Host tools against the real log formats (IPICO-167): music_bridge, iap_decode, probe_sweep, radio_play, stat_summary.
if python3 -I tools/test_log_tools.py > $OUT/test_log_tools.log 2>&1; then
  echo "OK    test_log_tools ($(grep -c . $OUT/test_log_tools.log) output lines)"
else
  echo "FAIL  test_log_tools"; head -20 $OUT/test_log_tools.log; fail=1
fi
# Expected log levels of the firmware log lines (IPICO-165): tools/log_catalog.py on the project tree.
if python3 -I tools/test_log_catalog.py > $OUT/test_log_catalog.log 2>&1; then
  echo "OK    test_log_catalog ($(grep -c . $OUT/test_log_catalog.log) output lines)"
else
  echo "FAIL  test_log_catalog"; head -20 $OUT/test_log_catalog.log; fail=1
fi
# AAC decoder (IPICO-193): the port against the reference ffmpeg (IPICO-75) and init/decode/close cycles under ASan (IPICO-82).
# Needs afconvert and ffmpeg (Mac tools). CI runs on Linux: without them the block is skipped, and the output says so.
if command -v afconvert > /dev/null 2>&1 && command -v ffmpeg > /dev/null 2>&1; then
  if zsh $P/aac/test_host.sh > $OUT/test_aac_host.log 2>&1; then
    echo "OK    test_aac_host ($(grep -c . $OUT/test_aac_host.log) output lines)"
  else
    echo "FAIL  test_aac_host"; tail -5 $OUT/test_aac_host.log; fail=1
  fi
  # test_cycles.sh exits with the status of head, so the pass is read from its output line.
  if zsh $PWD/$P/aac/test_cycles.sh $PWD/$P/aac/aac_shim.c 40 > $OUT/test_aac_cycles.log 2>&1 && grep -q "no memory errors" $OUT/test_aac_cycles.log; then
    echo "OK    test_aac_cycles ($(grep -c . $OUT/test_aac_cycles.log) output lines)"
  else
    echo "FAIL  test_aac_cycles"; head -8 $OUT/test_aac_cycles.log; fail=1
  fi
else
  echo "SKIP  test_aac_host, test_aac_cycles: afconvert or ffmpeg not found (Mac tools; CI runs on Linux, not checked there)"
fi
exit $fail
