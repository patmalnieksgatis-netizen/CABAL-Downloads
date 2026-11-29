import struct
import unittest

from importlib.util import module_from_spec,spec_from_file_location
from pathlib import Path

spec=spec_from_file_location("owner_reader",Path(__file__).with_name("Read-Diamond-NativeOwner.py"))
reader=module_from_spec(spec)
spec.loader.exec_module(reader)
scope={"__name__":"fixture"}
exec(reader.WORKER,scope)

class NativeOwnerProfileTests(unittest.TestCase):
    def setUp(self):
        self.memory={}
        self.reads=[]
        def put(address, data):
            self.memory.update((address+i,value) for i,value in enumerate(data))
        self.put=put
        def number(address,value,size=8):
            put(address,value.to_bytes(size,"little"))
        self.number=number
        self.manager,self.node,self.user,self.data,self.table=(
            0x30000000,0x30001000,0x30002000,0x30003000,0x30005000)
        put(self.manager,bytes(64))
        number(0x234b0c8,self.manager)
        number(self.manager+0x10,self.node)
        number(self.manager+0x28,1)
        put(self.node,bytes(48));number(self.node+40,self.user)
        number(self.user,self.table)
        number(self.user+0xe4,77,4);number(self.user+0xe8,self.data)
        number(self.user+0x104,2,4)
        number(self.data+0x890,1004,4);number(self.data+0xa24,16067,4)
        self.targets=[]
        for i,offset in enumerate((0x58,0x88,0x128,0x138,0x150)):
            target=0x40000000+i*64
            self.targets.append(target)
            number(self.table+offset,target);put(target,b"\x90"*32)
        for i,entry in enumerate((0x4115a0,0x410520,0x410c20)):
            slot=entry+0x100
            put(entry,bytes.fromhex("ff25")+struct.pack("<i",slot-entry-6))
            target=0x40001000+i*64
            number(slot,target);put(target,b"\xc3"*32)

    def read(self,address,size):
        self.assertLessEqual(size,256)
        self.reads.append((address,size))
        return bytes(self.memory[address+i] for i in range(size))

    def collect(self,owner=lambda address,execute:"fixture.so"):
        return scope["collect"](self.read,owner)

    def test_reads_callbacks_without_calls_or_writes(self):
        before=self.memory.copy()
        report=self.collect()
        self.assertEqual(self.memory,before)
        self.assertEqual(report["sessions"][0]["character"],16067)
        self.assertEqual([int(row["target"],16) for row in report["sessions"][0]["callbacks"]],self.targets)
        self.assertFalse(report["native_functions_called"])
        self.assertFalse(report["game_memory_written"])
        self.assertEqual(len(report["imports"]),3)

    def test_rejects_concurrent_generation_change(self):
        def read(address,size):
            result=self.read(address,size)
            if address==self.user+0xe4:
                self.number(self.user+0xe4,78,4)
            return result
        with self.assertRaisesRegex(RuntimeError,"OWNER_CHANGED"):
            scope["collect"](read,lambda address,execute:"fixture.so")

    def test_rejects_non_executable_callback(self):
        with self.assertRaisesRegex(RuntimeError,"CALLBACK_OUTSIDE"):
            self.collect(lambda address,execute:None)

    def test_rejects_cyclic_owner_tree(self):
        self.number(self.node+16,self.node)
        with self.assertRaisesRegex(RuntimeError,"OWNER_TREE_CHANGED"):
            self.collect()

    def test_accepts_empty_session_pool(self):
        self.number(self.manager+0x10,0)
        self.number(self.manager+0x28,0)
        self.assertEqual(self.collect()["sessions"],[])

if __name__=="__main__":
    unittest.main()
