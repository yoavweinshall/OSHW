#!/bin/bash

# Stop on critical setup errors
set -e

DEV0="/dev/slot0"
DEV1="/dev/slot1"
MAJOR=235

echo "=== 1. Compiling Kernel Module & User Programs ==="
make clean
make
gcc -O3 -Wall -Werror -std=c11 message_sender.c -o message_sender
gcc -O3 -Wall -Werror -std=c11 message_reader.c -o message_reader
echo "[PASS] Compilation clean with zero warnings."

echo "=== 2. Loading Module & Creating Device Nodes ==="
# Clean up previous runs if they exist
sudo rm -f $DEV0 $DEV1
sudo rmmod message_slot 2>/dev/null || true

sudo insmod message_slot.ko
sudo mknod $DEV0 c $MAJOR 0
sudo mknod $DEV1 c $MAJOR 1
sudo chmod 666 $DEV0 $DEV1
echo "[PASS] Module loaded and device files created."

# Disable immediate exit for functional & error tests
set +e

echo "=== 3. Functional Tests (Send, Read, Censorship, Overwrite) ==="

# Test 1: Basic write & read without censorship
./message_sender $DEV0 1 0 "Hello World"
OUT=$(./message_reader $DEV0 1)
if [ "$OUT" == "Hello World" ]; then
    echo "[PASS] Test 1: Basic send/read without censorship"
else
    echo "[FAIL] Test 1: Expected 'Hello World', got '$OUT'"
fi

# Test 2: Persistence (multiple reads of the same message)
OUT2=$(./message_reader $DEV0 1)
if [ "$OUT2" == "Hello World" ]; then
    echo "[PASS] Test 2: Message persisted across multiple reads"
else
    echo "[FAIL] Test 2: Expected 'Hello World', got '$OUT2'"
fi

# Test 3: Censorship enabled (every 4th char at indices 3, 7, 11... replaced with '#')
# "abcdefghij" -> "abc#efg#ij"
./message_sender $DEV0 2 1 "abcdefghij"
OUT=$(./message_reader $DEV0 2)
if [ "$OUT" == "abc#efg#ij" ]; then
    echo "[PASS] Test 3: Censorship enabled (every 4th char replaced)"
else
    echo "[FAIL] Test 3: Expected 'abc#efg#ij', got '$OUT'"
fi

# Test 4: Overwriting an existing channel
./message_sender $DEV0 1 1 "12345678"
OUT=$(./message_reader $DEV0 1)
if [ "$OUT" == "123#567#" ]; then
    echo "[PASS] Test 4: Overwriting channel 1 with censored message"
else
    echo "[FAIL] Test 4: Expected '123#567#', got '$OUT'"
fi

# Test 5: Isolation between different minor numbers (/dev/slot0 vs /dev/slot1)
./message_sender $DEV1 1 0 "Device 1 Msg"
OUT_DEV0=$(./message_reader $DEV0 1)
OUT_DEV1=$(./message_reader $DEV1 1)
if [ "$OUT_DEV0" == "123#567#" ] && [ "$OUT_DEV1" == "Device 1 Msg" ]; then
    echo "[PASS] Test 5: Isolation between minor 0 and minor 1"
else
    echo "[FAIL] Test 5: Device isolation failed (dev0='$OUT_DEV0', dev1='$OUT_DEV1')"
fi

# Test 6: Max message length (128 bytes)
MSG_128=$(printf 'A%.0s' {1..128})
./message_sender $DEV0 10 0 "$MSG_128"
OUT=$(./message_reader $DEV0 10)
if [ "$OUT" == "$MSG_128" ]; then
    echo "[PASS] Test 6: 128-byte max message length"
else
    echo "[FAIL] Test 6: 128-byte message mismatch"
fi

echo "=== 4. Error Handling Tests ==="

# Test 7: Reading from empty/non-existent channel (EWOULDBLOCK)
./message_reader $DEV0 99 2>/dev/null
if [ $? -ne 0 ]; then
    echo "[PASS] Test 7: Reading empty channel failed as expected"
else
    echo "[FAIL] Test 7: Reading empty channel should fail"
fi

# Test 8: Channel ID 0 (EINVAL)
./message_sender $DEV0 0 0 "test" 2>/dev/null
if [ $? -ne 0 ]; then
    echo "[PASS] Test 8: Channel ID 0 rejected"
else
    echo "[FAIL] Test 8: Channel ID 0 should be rejected"
fi

# Test 9: Invalid censorship mode (EINVAL)
./message_sender $DEV0 3 2 "test" 2>/dev/null
if [ $? -ne 0 ]; then
    echo "[PASS] Test 9: Invalid censorship mode (2) rejected"
else
    echo "[FAIL] Test 9: Invalid censorship mode should be rejected"
fi

# Test 10: Empty message 0 bytes (EMSGSIZE)
./message_sender $DEV0 3 0 "" 2>/dev/null
if [ $? -ne 0 ]; then
    echo "[PASS] Test 10: Empty message (0 bytes) rejected"
else
    echo "[FAIL] Test 10: Empty message should be rejected"
fi

# Test 11: Message > 128 bytes (EMSGSIZE)
MSG_129=$(printf 'B%.0s' {1..129})
./message_sender $DEV0 3 0 "$MSG_129" 2>/dev/null
if [ $? -ne 0 ]; then
    echo "[PASS] Test 11: Oversized message (129 bytes) rejected"
else
    echo "[FAIL] Test 11: Oversized message should be rejected"
fi

# Test 12: Wrong CLI arguments count
./message_sender $DEV0 3 0 2>/dev/null
if [ $? -ne 0 ]; then
    echo "[PASS] Test 12: Wrong argument count rejected"
else
    echo "[FAIL] Test 12: Wrong argument count should be rejected"
fi

echo "=== 5. Cleanup ==="
sudo rm -f $DEV0 $DEV1
sudo rmmod message_slot
make clean
rm -f message_sender message_reader
echo "[PASS] Cleanup complete (check 'dmesg | tail' to verify no kernel oops)."