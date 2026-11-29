"""Exercise debugger attachment and detachment against a local test process."""
import contextlib
import hashlib
import io
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

from trace_native_session_lifecycle import WORKER

DEBUGGER = os.environ.get("DIAMOND_TEST_GDB") or shutil.which("gdb")

@unittest.skipUnless(DEBUGGER and shutil.which("gcc"), "requires gdb and gcc")
class NativeTraceTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.directory = tempfile.TemporaryDirectory(prefix="diamond-trace-test-")
        root = Path(cls.directory.name)
        source = root / "target.c"
        source.write_text("""
#include <sys/prctl.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
static unsigned char user[512], data[0x2c000], frame[18], context[32];
static unsigned char save_frame[0x5433], transition_frame[0x5448];
__attribute__((noinline)) void transition(void* u, void* c) { __asm__ volatile(""); }
__attribute__((noinline)) void unlink_session(void* u, void* c) { __asm__ volatile(""); }
__attribute__((noinline)) void remove_link(void* u, void* c) { __asm__ volatile(""); }
__attribute__((noinline)) void native_route(void* p, void* d) { __asm__ volatile(""); }
__attribute__((noinline)) void native_transition(void* p, void* d) { __asm__ volatile(""); }
int main(int argc, char **argv) {
    prctl(PR_SET_PTRACER, PR_SET_PTRACER_ANY, 0, 0, 0);
    uint32_t generation=77, character=24055, flags=0x802;
    uint32_t native_field_1560=69328;
    uint64_t data_pointer=(uintptr_t)data, user_pointer=(uintptr_t)user;
    uint64_t packet_pointer=(uintptr_t)frame, bytes=18;
    memcpy(user+0xe4,&generation,4); memcpy(user+0xe8,&data_pointer,8);
    memcpy(data+0xa24,&character,4); memcpy(data+0x1560,&native_field_1560,4);
    memcpy(context,&user_pointer,8); memcpy(context+8,&packet_pointer,8);
    memcpy(context+16,&bytes,8); memcpy(context+24,&generation,4);
    frame[8]=0xf0; frame[9]=7;
    memcpy(frame+10,&character,4); memcpy(frame+14,&flags,4);
    uint32_t save_bytes=sizeof(save_frame), transition_bytes=sizeof(transition_frame);
    save_frame[0]=transition_frame[0]=0xf3;
    save_frame[1]=transition_frame[1]=0xc8;
    save_frame[12]=46; transition_frame[12]=42;
    memcpy(save_frame+4,&save_bytes,4); memcpy(transition_frame+4,&transition_bytes,4);
    memcpy(save_frame+14,&native_field_1560,4);
    memcpy(transition_frame+35,&native_field_1560,4);
    memcpy(save_frame+14+13,&character,4); memcpy(transition_frame+35+13,&character,4);
    memcpy(save_frame+14+0x15ec,&flags,4); memcpy(transition_frame+35+0x15ec,&flags,4);
    for (;;) {
        if (argc == 1) {
            transition(user,context); unlink_session(user,context); remove_link(user,context);
            native_route(save_frame,data); native_transition(transition_frame,data);
        }
        usleep(10000);
    }
}
""")
        cls.target = root / "target"
        subprocess.run(["gcc", "-O0", "-g", "-no-pie", str(source),
                        "-o", str(cls.target)], check=True)
        cls.symbols = {s[-1]: "0x"+s[0] for line in subprocess.check_output(
            ["nm", str(cls.target)], text=True).splitlines()
            if len(s := line.split()) == 3}

    @classmethod
    def tearDownClass(cls):
        cls.directory.cleanup()

    def fixture(self):
        namespace = {}
        exec(WORKER, namespace)
        namespace["WORLD_SHA"] = hashlib.sha256(self.target.read_bytes()).hexdigest()
        namespace["LIFECYCLE_SITES"] = tuple(
            (int(self.symbols[name],16),label) for name,label in
            (("transition","world_transition"),("unlink_session","unlink"),
             ("remove_link","remove_link")))
        namespace["SAVE_SITES"] = tuple(
            (int(self.symbols[name],16),label) for name,label in
            (("transition","save"),("unlink_session","owner_ack"),
             ("remove_link","transport_close"),("native_route","save_route"),
             ("native_transition","transition_save_route")))
        return namespace

    def run_fixture(self, namespace, idle=False, expect_failure=False, save_lifetime=False):
        output = io.StringIO()
        target = subprocess.Popen([str(self.target), *(["idle"] if idle else [])])
        try:
            with contextlib.redirect_stdout(output):
                if expect_failure:
                    with self.assertRaises(RuntimeError):
                        namespace["run"](target.pid, DEBUGGER, 0.1)
                else:
                    namespace["run"](target.pid, DEBUGGER, 0.1 if idle else 5,
                                     save_lifetime=save_lifetime)
            self.assertIsNone(target.poll())
            status = Path(f"/proc/{target.pid}/status").read_text()
            self.assertRegex(status, r"TracerPid:\s+0\b")
        finally:
            target.terminate()
            target.wait(timeout=5)
        return output.getvalue()

    def test_hit_limit_detaches(self):
        output = self.run_fixture(self.fixture())
        self.assertEqual(output.count("DIAMOND_CALL "), 12)
        self.assertIn("DIAMOND_LIFECYCLE_TRACE_COMPLETE", output)

    def test_timer_detaches_without_signalling_target(self):
        output = self.run_fixture(self.fixture(), idle=True)
        self.assertNotIn("DIAMOND_CALL ", output)
        self.assertIn("DIAMOND_TRACE_DETACHED", output)

    def test_save_profile_reads_owner_and_queue_generation(self):
        output = self.run_fixture(self.fixture(), save_lifetime=True)
        rows = [json.loads(line[len("DIAMOND_CALL "):]) for line in output.splitlines()
                if line.startswith("DIAMOND_CALL ")]
        self.assertEqual(len(rows),40)
        for row in rows:
            state = row["state"]
            self.assertEqual(state["character"],24055)
            self.assertEqual(state["native_field_1560"],69328)
            self.assertEqual(state["pending"],[0,0,0])
            self.assertNotIn("snapshot_incomplete",state)
            if row["event"] in ("save_route","transition_save_route"):
                self.assertEqual(state["saved_character"],24055)
                self.assertEqual(state["save_flags"],0x802)
                self.assertEqual(state["packet_command"],46 if row["event"]=="save_route" else 42)
            else:
                self.assertEqual(state["generation"],77)
            if row["event"] == "owner_ack":
                self.assertEqual(state["queued_generation"],77)
                self.assertEqual(state["packet_command"],2032)
                self.assertEqual(state["save_flags"],0x802)
        self.assertIn("DIAMOND_TRACE_DETACHED",output)

    def test_source_error_detaches(self):
        namespace = self.fixture()
        namespace["GDB_SOURCE"] = "breaks=[]\nraise RuntimeError('fixture')"
        output = self.run_fixture(namespace, expect_failure=True)
        self.assertIn("DIAMOND_TRACE_DETACHED", output)

    def test_wrong_hash_prevents_attachment(self):
        namespace = self.fixture()
        namespace["WORLD_SHA"] = "0"*64
        output = self.run_fixture(namespace, expect_failure=True)
        self.assertNotIn("DIAMOND_TRACE_READY", output)

if __name__ == "__main__":
    unittest.main()
