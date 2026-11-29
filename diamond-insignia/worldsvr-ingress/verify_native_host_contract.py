#!/usr/bin/env python3
"""Exercise pinned dispatch, WarExp save accounting and cmd47 clear semantics.

Original instructions execute in Unicorn with clock/network/SQL services
absent. This is not proof of a live owner lifetime or durable SQL commit.
No supplied game binaries or source are copied into the repository.
"""
import argparse
import hashlib
import json
import re
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent/'native/grade2-ingress'))
from verify_world_48_ticket_helper import segments, mapped
from unicorn import Uc, UC_ARCH_X86, UC_MODE_64, UC_HOOK_CODE
from unicorn.x86_const import *

WORLD_SHA='caec7772acd22fd8918cfac386845c644451781e48c51975eaefed334c6705c3'
DBA_SHA='474acd9fec66cde11a55458d77b6b352aacc2a003385d2e9b79fd817b1f4ffce'


class Image:
    def __init__(self, path, expected):
        self.raw=Path(path).read_bytes()
        if hashlib.sha256(self.raw).hexdigest()!=expected:
            raise ValueError('NATIVE_BINARY_PROFILE_DIFFERS')
        self.regions=segments(self.raw)

    def read(self, at, n):
        return mapped(self.raw,self.regions,at,n)



def audit_ack_queue(world):
    """Execute the original IPC-to-owner-queue conversion with service stubs."""
    u=Uc(UC_ARCH_X86,UC_MODE_64)
    for start,size in ((0x7de000,0x1000),(0xb2c000,0x2000),
                       (0x410000,0x1000),(0x35000000,0x10000)):
        u.mem_map(start,size)
    u.mem_write(0x7dec1d,world.read(0x7dec1d,0x7dec9a-0x7dec1d))
    arena=0x35000000
    source,copied,ctx,layer,stack=(arena+0x1000,arena+0x2000,
                                 arena+0x3000,arena+0x4000,arena+0x8000)
    frames=[]; allocation_ok=True

    def ret(value=0):
        sp=u.reg_read(UC_X86_REG_RSP)
        target=struct.unpack('<Q',u.mem_read(sp,8))[0]
        u.reg_write(UC_X86_REG_RAX,value)
        u.reg_write(UC_X86_REG_RSP,sp+8)
        u.reg_write(UC_X86_REG_RIP,target)

    def hook(uc,at,size,opaque):
        if at==0xb2c580:
            assert uc.reg_read(UC_X86_REG_RDI)==18
            ret(copied if allocation_ok else 0)
        elif at==0x410540:
            assert uc.reg_read(UC_X86_REG_RDI)==copied
            assert uc.reg_read(UC_X86_REG_RSI)==source
            assert uc.reg_read(UC_X86_REG_RDX)==18
            uc.mem_write(copied,bytes(uc.mem_read(source,18)))
            ret(copied)
        elif at==0xb2d370:
            assert uc.reg_read(UC_X86_REG_RDI)==layer
            queued=uc.reg_read(UC_X86_REG_RSI)
            user,packet,n=struct.unpack('<QQQ',uc.mem_read(queued,24))
            opaque_context=bytes(uc.mem_read(queued,64))
            assert opaque_context[60]==1
            assert uc.reg_read(UC_X86_REG_RDX)==0
            generation=struct.unpack('<I',uc.mem_read(queued+24,4))[0]
            assert (user,packet,n)==(ctx,copied,18)
            frames.append((bytes(uc.mem_read(packet,n)),generation))
            ret()
    u.hook_add(UC_HOOK_CODE,hook)
    cases=[]
    original=struct.pack('<HHI HII',0xb7e2,18,0,47,4242,2)
    for generation in (1,77,0xffffffff):
        for allocation_ok in (False,True):
            before=len(frames)
            u.mem_write(source,original)
            u.mem_write(ctx+0xe4,struct.pack('<I',generation))
            for register,value in ((UC_X86_REG_RBX,source),(UC_X86_REG_R12,ctx),
                                   (UC_X86_REG_R13,layer),(UC_X86_REG_RBP,stack),
                                   (UC_X86_REG_RSP,stack-0x200)):
                u.reg_write(register,value)
            u.emu_start(0x7dec1d,0x7dec9a,count=100)
            assert bytes(u.mem_read(source,18))==original
            if allocation_ok:
                expected=original[:8]+struct.pack('<H',2032)+original[10:]
                assert frames[-1]==(expected,generation) and len(frames)==before+1
            else:
                assert len(frames)==before
            cases.append(dict(generation=generation,allocation_ok=allocation_ok,
                              queued=len(frames)>before))
    # Execute the real queue's copy call and verify all opaque routing bytes.
    u.mem_map(0x411000,0x1000)
    u.mem_write(0xb2d3e9,world.read(0xb2d3e9,0x10))
    context_bytes=bytes(range(64))
    u.mem_write(source,context_bytes)
    def copy_context(uc,at,size,opaque):
        if at==0x411720:
            assert uc.reg_read(UC_X86_REG_RDI)==copied
            assert uc.reg_read(UC_X86_REG_RSI)==source
            assert uc.reg_read(UC_X86_REG_RDX)==64
            uc.mem_write(copied,bytes(uc.mem_read(source,64)))
            ret()
    u.hook_add(UC_HOOK_CODE,copy_context)
    u.reg_write(UC_X86_REG_RBX,source)
    u.reg_write(UC_X86_REG_R14,copied)
    u.reg_write(UC_X86_REG_RSP,stack-0x200)
    u.emu_start(0xb2d3e9,0xb2d3f9,count=10)
    assert bytes(u.mem_read(copied,64))==context_bytes
    return dict(context_bytes=64,opaque_routing_preserved=True,ipc_command=47,itc_command=2032,bytes=18,cases=cases,
                original_packet_preserved=True,queue_service_substituted=True,
                session_lifetime_proven=False)


def audit_uninitialize_boundary(world):
    """Execute the original registration slice and initial reset instructions."""
    u=Uc(UC_ARCH_X86,UC_MODE_64)
    for at,n in ((0x8ef000,0x1000),(0xad6000,0x1000),
                 (0x235f000,0x2000),(0x36000000,0x60000)):
        u.mem_map(at,n)
    u.mem_write(0x8ef259,world.read(0x8ef259,0x8ef285-0x8ef259))
    u.mem_write(0xad6060,world.read(0xad6060,0xad6097-0xad6060))
    arena=0x36000000
    procedure,vector,data,stack=arena,arena+0x1000,arena+0x10000,arena+0x58000
    slot=0x235f8c0+143*8
    assert slot==0x235fd38
    u.mem_write(slot,struct.pack('<Q',procedure))
    u.mem_write(procedure,struct.pack('<QQQ',vector,vector,vector+8))
    u.reg_write(UC_X86_REG_RBP,stack)
    u.reg_write(UC_X86_REG_RSP,stack-0x4000)
    u.emu_start(0x8ef259,0x8ef285,count=30)
    assert struct.unpack('<Q',u.mem_read(vector,8))[0]==0xa4a130
    assert struct.unpack('<Q',u.mem_read(procedure+8,8))[0]==vector+8
    u.mem_write(data+0xa24,struct.pack('<QI',16067,0xffffffff))
    u.reg_write(UC_X86_REG_RDI,data)
    u.reg_write(UC_X86_REG_RSP,stack)
    u.emu_start(0xad6060,0xad6097,count=30)
    assert bytes(u.mem_read(data+0xa24,12))==bytes(12)
    return dict(user_opcode=143,handler='0xA4A130',registration_slot=hex(slot),
                reset_entry='0xAD6060',character_index_offset='0xA24',
                character_identity_cleared=True,
                original_registration_and_reset_prefix_executed=True,
                full_native_cleanup_executed=False,lifetime_hold_proven=False)


def audit_lifecycle_registration(world):
    u=Uc(UC_ARCH_X86,UC_MODE_64)
    for at,n in ((0x8ee000,0x1000),(0x2357000,0x1000),(0x38000000,0x10000)):
        u.mem_map(at,n)
    arena=0x38000000
    cases=[]
    for opcode,start,end,handler in ((1,0x8eee0b,0x8eee43,0x879060),
                                   (2,0x8eee51,0x8eee89,0x879520)):
        procedure=arena+opcode*0x100
        vector=arena+opcode*0x100+0x40
        slot=0x2357bc0+opcode*8
        u.mem_write(slot,struct.pack('<Q',procedure))
        u.mem_write(procedure,struct.pack('<QQQ',vector,vector,vector+8))
        u.mem_write(start,world.read(start,end-start))
        u.reg_write(UC_X86_REG_RBP,arena+0xf000)
        u.reg_write(UC_X86_REG_RSP,arena+0xf000)
        u.emu_start(start,end,count=20)
        assert struct.unpack('<Q',u.mem_read(vector,8))[0]==handler
        assert u.mem_read(procedure+0x20,1)==b'\x01'
        cases.append(dict(other_opcode=opcode,handler=hex(handler),locking=1))
    return dict(original_registration_executed=True,routes=cases)


def audit_native_consume_call(world):
    u=Uc(UC_ARCH_X86,UC_MODE_64)
    for at,n in ((0xa41000,0x1000),(0x846000,0x1000),(0x39000000,0x20000)):
        u.mem_map(at,n)
    start,end=0xa41694,0xa416d4
    u.mem_write(start,world.read(start,end-start))
    data,frame,stack=0x39000000,0x39010000,0x3901e000
    u.mem_write(data+0x16e0,struct.pack('<qqq',35000,90000,7))
    u.mem_write(frame+10,struct.pack('<HHH',2,3,9))
    u.mem_write(stack-0x120,struct.pack('<I',33554961))
    u.mem_write(stack-0x138,struct.pack('<I',100))
    calls=[]
    def consume(uc,at,size,opaque):
        if at!=0x846e20:return
        assert uc.reg_read(UC_X86_REG_RDI)==data
        assert uc.reg_read(UC_X86_REG_RSI)==0xc834
        assert uc.reg_read(UC_X86_REG_RDX)==33554961
        assert uc.reg_read(UC_X86_REG_RCX)==1
        assert uc.reg_read(UC_X86_REG_R8)==100
        assert uc.reg_read(UC_X86_REG_R9)==frame+12
        sp=uc.reg_read(UC_X86_REG_RSP)
        assert struct.unpack('<I',uc.mem_read(sp+8,4))[0]==2
        calls.append(True)
        uc.reg_write(UC_X86_REG_RIP,struct.unpack('<Q',uc.mem_read(sp,8))[0])
        uc.reg_write(UC_X86_REG_RSP,sp+8)
    u.hook_add(UC_HOOK_CODE,consume)
    for reg,value in ((UC_X86_REG_RAX,30000),(UC_X86_REG_R13,data),
                      (UC_X86_REG_R14,frame),(UC_X86_REG_R15,35000),
                      (UC_X86_REG_RBP,stack),(UC_X86_REG_RSP,stack-0x400)):
        u.reg_write(reg,value)
    u.emu_start(start,end,count=30)
    assert calls==[True]
    assert struct.unpack('<qqq',u.mem_read(data+0x16e0,24))==(5000,90000,30007)
    return dict(original_caller_executed=True,consume_entry='0x846E20',
                reason='0xC834',item=33554961,mode=1,required_count=100,
                count_argument_bits=32,slot_element_bits=16,
                slot_count_stack_argument_bits=32,native_consume_substituted=True,
                native_consume_side_effects_proven=False)


def audit_native_owner_reuse_and_reply(world):
    """Execute observed owner-reset/reuse and the original reply dispatch."""
    u=Uc(UC_ARCH_X86,UC_MODE_64)
    for at,size in ((0xb3c000,0x1000),(0xb30000,0x1000),(0xb3e000,0x1000),
                    (0x75d000,0x1000),(0x1013000,0x2000),(0x2388000,0x1000),
                    (0x3a000000,0x10000)):
        u.mem_map(at,size)
    table=0x10135e8
    u.mem_write(table,world.read(table,0x178))
    callbacks=((0x58,0xb433b0),(0x88,0x411c90),(0x128,0xb3fce0),
               (0x138,0xb3fb40),(0x150,0xb3c570),(0x168,0xb30de0))
    for offset,target in callbacks:
        assert struct.unpack('<Q',u.mem_read(table+offset,8))[0]==target
    receipt=json.loads(Path(__file__).with_name(
        "native_owner_operator_receipt_20261129.json").read_text())
    assert receipt["world_sha256"]==WORLD_SHA and receipt["vtable"]==hex(table)
    for callback in receipt["callbacks"]:
        target=int(callback["target"],16)
        offset=int(callback["offset"],16)
        assert (offset,target) in callbacks
        assert world.read(target,32)==bytes.fromhex(callback["code"])
    user,frame,stack,end=0x3a001000,0x3a002000,0x3a00e000,0x3a00f000
    u.mem_write(user,bytes([0xa5])*0x230)
    u.mem_write(user+0xe4,struct.pack('<IQ',18,0x3a008000))
    u.reg_write(UC_X86_REG_RBX,user)
    u.mem_write(0xb3c5bd,world.read(0xb3c5bd,0xb3c5ff-0xb3c5bd))
    u.emu_start(0xb3c5bd,0xb3c5ff,count=30)
    assert struct.unpack('<I',u.mem_read(user+0x104,4))[0]==0
    assert struct.unpack('<IQ',u.mem_read(user+0xe4,12))==(18,0x3a008000)
    u.mem_write(0xb3c683,world.read(0xb3c683,0xb3c692-0xb3c683))
    u.reg_write(UC_X86_REG_RBX,user)
    u.reg_write(UC_X86_REG_RAX,19)
    u.emu_start(0xb3c683,0xb3c692,count=10)
    assert struct.unpack('<I',u.mem_read(user+0xe4,4))[0]==19
    assert struct.unpack('<I',u.mem_read(0x23886f0,4))[0]==20

    for at,size in ((0x75d4e0,0x11),(0xb30de0,0xf),
                    (0xb3e460,0x900)):
        u.mem_write(at,world.read(at,size))
    u.mem_write(user,struct.pack('<Q',table))
    packet=bytes.fromhex('e2b70700da0b01')
    u.mem_write(frame,packet)
    accepted=0
    calls=[]
    rejected=[]
    def hooks(uc,at,size,opaque):
        if at==0xb3e460:
            assert uc.reg_read(UC_X86_REG_RDI)==user
            assert uc.reg_read(UC_X86_REG_RSI)==frame
            assert uc.reg_read(UC_X86_REG_RDX)==7
            assert uc.reg_read(UC_X86_REG_RCX)==1
            assert bytes(uc.mem_read(frame,7))==packet
            calls.append(accepted)
            sp=uc.reg_read(UC_X86_REG_RSP)
            target=struct.unpack('<Q',uc.mem_read(sp,8))[0]
            uc.reg_write(UC_X86_REG_RAX,accepted)
            uc.reg_write(UC_X86_REG_RSP,sp+8)
            uc.reg_write(UC_X86_REG_RIP,target)
        elif at==0xb3e613:
            rejected.append(True)
            uc.emu_stop()
    u.hook_add(UC_HOOK_CODE,hooks)
    for accepted in (0,1):
        u.mem_write(stack,struct.pack('<Q',end))
        for register,value in ((UC_X86_REG_RDI,user),(UC_X86_REG_RSI,frame),
                               (UC_X86_REG_RDX,7),(UC_X86_REG_RSP,stack)):
            u.reg_write(register,value)
        u.emu_start(0x75d4e0,end,count=20)
        assert u.reg_read(UC_X86_REG_RAX)==accepted
    # Execute each actual Boolean result instruction up to the shared epilogue.
    for start,expected in ((0xb3e61b,0),(0xb3e6f8,1)):
        u.reg_write(UC_X86_REG_RAX,0x1234)
        u.emu_start(start,0xb3e61d,count=5)
        assert u.reg_read(UC_X86_REG_RAX)==expected
    for state in (4,5):
        before=len(rejected)
        u.mem_write(user+0x104,struct.pack('<I',state))
        u.reg_write(UC_X86_REG_RBX,user)
        u.emu_start(0xb3e4d2,0xb3e4df,count=20)
        assert (len(rejected)>before)==(state==4)
    before=len(rejected)
    u.mem_write(user+0xb0,struct.pack('<i',-1))
    u.reg_write(UC_X86_REG_RBX,user)
    u.emu_start(0xb3e4a9,0xb3e4b8,count=40)
    assert len(rejected)==before+1
    return dict(vtable=hex(table),operator_callback_prefixes_match=True,callbacks=[dict(offset=hex(a),target=hex(b))
                for a,b in callbacks],after_unlink_state=0,
                unlink_preserves_generation_and_data_pointer=True,
                reuse_assigns_new_generation=True,original_sender='0x75D4E0',
                unicast_entry='0xB30DE0',queue_entry='0xB3E460',
                encryption_mode=1,accepted_result=1,failure_result=0,
                active_state_observed=5,state4_rejected_by_sender=True,
                closed_socket_rejected_by_sender=True,
                queue_service_substituted=True,native_lifetime_hold_proven=False)


def audit_material_debit_and_saved_slot(world):
    """Execute native B0 debit and row serialization with supplied metadata."""
    u=Uc(UC_ARCH_X86,UC_MODE_64)
    item=33554961
    metadata=0x12e8e00+(((item>>25)&3)*25<<15)+(item&0xfff)*200
    for at,n in ((0xae0000,0x2000),(0x8bd000,0x1000),
                 (metadata&~4095,0x2000),(0x37000000,0x10000)):
        u.mem_map(at,n)
    u.mem_write(0xae0e90,world.read(0xae0e90,0xae12d0-0xae0e90))
    u.mem_write(0x8bde3b,world.read(0x8bde3b,0x8bde74-0x8bde3b))
    entry,out,stack,end=0x37001000,0x37002000,0x37008000,0x3700f000
    u.mem_write(metadata+0x38,struct.pack('<Ii',0xb0,999))

    def call(at):
        u.mem_write(stack,struct.pack('<Q',end))
        u.reg_write(UC_X86_REG_RSP,stack)
        u.emu_start(at,end,count=1000)
        assert u.reg_read(UC_X86_REG_RIP)==end
        return u.reg_read(UC_X86_REG_RAX)

    # This metadata was observed on the operator's VM. Its contents are
    # supplied here, rather than recovered from a static ELF BSS section.
    cases=0
    for quantity in range(1,1000):
        u.mem_write(entry,struct.pack('<IIQQQI',47,1,item,901,quantity,0))
        u.reg_write(UC_X86_REG_RDI,entry+8)
        count=call(0xae0e90)
        assert count==quantity # Unmasked numeric option for B0.
        u.reg_write(UC_X86_REG_RDI,entry+8)
        u.reg_write(UC_X86_REG_RSI,100)
        u.reg_write(UC_X86_REG_RDX,out)
        exhausted=call(0xae0fd0)&255
        remaining=struct.unpack('<Q',u.mem_read(entry+24,8))[0]
        consumed=struct.unpack('<Q',u.mem_read(out,8))[0]
        assert remaining==max(0,quantity-100)
        assert consumed==min(quantity,100)
        assert exhausted==(quantity<=100)
        cases+=1
    slots=(47,50,511,521)
    for slot in slots:
        u.mem_write(entry,struct.pack('<IIQQQI',slot,1,item,901,899,17))
        u.mem_write(stack-0x4c,bytes(4))
        for reg,value in ((UC_X86_REG_RBX,entry),(UC_X86_REG_R15,out),
                          (UC_X86_REG_RBP,stack)):
            u.reg_write(reg,value)
        u.emu_start(0x8bde3b,0x8bde74,count=100)
        expected=struct.pack('<QQQHI',item,901,899,slot,17)
        assert bytes(u.mem_read(out,30))==expected
    return dict(debit_function='0xAE0FD0',count_function='0xAE0E90',
                metadata_supplied=dict(kind='0xB0',maximum=999),
                quantity_cases=cases,requested_debit=100,
                count_helper_returns_full_numeric_option_for_b0=True,
                debit_helper_uses_plain_numeric_option=True,
                exhausted_return_requires_separate_slot_removal=True,
                serialize_entry='0x8BDE3B',serialized_row_bytes=30,
                physical_slots_preserved=list(slots),
                full_slot_removal_executed=False,
                runtime_hooks_verified=False,live_character_modified=False)


def audit_native_save_header(world,dba):
    u=Uc(UC_ARCH_X86,UC_MODE_64)
    for at,n in ((0x7dd000,0x2000),(0x8be000,0x1000),
                 (0x53a000,0x1000),(0x38000000,0x80000)):
        u.mem_map(at,n)
    u.mem_write(0x7deb5e,world.read(0x7deb5e,0x7deb88-0x7deb5e))
    u.mem_write(0x8be485,world.read(0x8be485,0x8be4a9-0x8be485))
    u.mem_write(0x8be647,world.read(0x8be647,0x8be657-0x8be647))
    u.mem_write(0x7dda70,world.read(0x7dda70,0x7ddaa8-0x7dda70))
    u.mem_write(0x53abf4,dba.read(0x53abf4,0x53ac24-0x53abf4))
    stack,data=0x38060000,0x38001000
    packet=stack-0x4d020
    u.reg_write(UC_X86_REG_RBP,stack)
    u.emu_start(0x7deb5e,0x7deb88,count=50)
    raw=bytes(u.mem_read(packet,14))
    assert struct.unpack_from('<H',raw,0)[0]==0xc8f3
    assert struct.unpack_from('<I',raw,4)[0]==0x5434
    assert struct.unpack_from('<H',raw,12)[0]==46
    u.mem_write(stack-0x240,struct.pack('<Q',data))
    u.mem_write(stack-0x248,struct.pack('<Q',packet+14))
    u.mem_write(data+0x1560,struct.pack('<I',69328))
    u.mem_write(data+0xa24,struct.pack('<I',24055))
    u.emu_start(0x8be485,0x8be4a9,count=50)
    assert struct.unpack('<I',u.mem_read(packet+14,4))[0]==69328
    u.reg_write(UC_X86_REG_RDI,data)
    u.reg_write(UC_X86_REG_RAX,packet+14)
    u.emu_start(0x8be647,0x8be657,count=20)
    assert struct.unpack('<I',u.mem_read(packet+14+0x0d,4))[0]==24055
    u.mem_write(packet+14+0x15ec,struct.pack('<I',0x802))
    u.reg_write(UC_X86_REG_R12,packet)
    u.emu_start(0x53abf4,0x53ac24,count=30)
    expected_ack=struct.pack('<HHIHII',0xb7e2,18,0,47,24055,0x802)
    assert bytes(u.mem_read(stack-0xa0,18))==expected_ack
    # The final size update adds the fixed header/body prefix to variable data.
    assert world.read(0x7debaa,5)==bytes.fromhex('0533540000')
    # Normal character selection / disconnect uses a distinct IPC42 envelope.
    # The shared packed character body starts at +0x23 in that envelope.
    u.emu_start(0x7dda70,0x7ddaa8,count=30)
    transition=stack-0x4d030
    assert struct.unpack('<H',u.mem_read(transition,2))[0]==0xc8f3
    assert struct.unpack('<H',u.mem_read(transition+12,2))[0]==42
    assert u.reg_read(UC_X86_REG_RDI)==transition+0x23
    assert world.read(0x7ddc1d,7)==bytes.fromhex('4181c648540000')
    call=world.read(0x7ddc8a,5)
    assert call[0]==0xe8 and 0x7ddc8f+struct.unpack('<i',call[1:])[0]==0x7e1360
    return dict(header_bytes=14,magic='0xC8F3',command=46,
                frame_length_offset=4,command_offset=12,
                save_character_offset=14+0x0d,native_save_character_field='0xA24',
                first_body_field_native_offset='0x1560',
                first_body_field_is_character=False,
                minimum_fixed_prefix='0x5433',
                original_header_and_character_store_executed=True,
                dba_ack_character_and_flags_echo_executed=True,
                transition_save=dict(command=42,body_offset=35,
                                     character_offset=48,minimum_fixed_prefix='0x5448',
                                     native_send_entry='0x7E1360'),
                variable_inventory_layout_validated=False)


def audit(world_path, dba_path):
    world=Image(world_path,WORLD_SHA)
    dba=Image(dba_path,DBA_SHA)
    # These are field/order anchors, not guesses from the old SDK struct.
    pins=(
        (world,0xa41694,'490185f0160000'),
        (world,0xa416a4,'4d89bde0160000'),
        (world,0x8be6d8,'488b97e0160000'),
        (world,0x8be6df,'48899099000000'),
        (world,0x8be6e6,'488b97e8160000'),
        (world,0x8be6ed,'488990a1000000'),
        (world,0x8be6f4,'488b97f0160000'),
        (world,0x8be6fb,'488990a9000000'),
        (dba,0x53730e,'488bb399000000'),
        (dba,0x537321,'488bb3a1000000'),
        (dba,0x537334,'488bb3a9000000'),
        (world,0xb2e48d,'49837e3801'),
        (world,0xb2e494,'41807f2000'),
    )
    for image,at,hex_bytes in pins:
        if image.read(at,len(bytes.fromhex(hex_bytes)))!=bytes.fromhex(hex_bytes):
            raise ValueError('NATIVE_INSTRUCTION_CHANGED:'+hex(at))
    declaration=dba.read(0x600960,18000).split(b'\0',1)[0].decode('ascii')
    parameters=re.findall(r':(\w+)<',declaration)
    if parameters[63:66]!=['WarExpStatus','warExpEarn','warExpUsed']:
        raise ValueError('NATIVE_SQL_BINDING_ORDER_CHANGED')

    u=Uc(UC_ARCH_X86,UC_MODE_64)
    for start,size in ((0xa41000,0x1000),(0x8be000,0x1000),(0x537000,0x1000),
                       (0x452000,0x1000),(0xb2e000,0x1000),(0xb49000,0x1000),
                       (0x410000,0x2000),(0x30000000,0x40000),
                       (0x7de000,0x2000),(0xadd000,0x1000),
                       (0x2163000,0x1000),(0x75d000,0x1000)):
        u.mem_map(start,size)
    u.mem_write(0xa41694,world.read(0xa41694,0x17))
    u.mem_write(0x8be6d8,world.read(0x8be6d8,0x2a))
    u.mem_write(0x53730e,dba.read(0x53730e,0x39))
    # Includes the original branches to lock/unlock blocks at 0xB2E930/918.
    u.mem_write(0xb2e000,world.read(0xb2e000,0x1000))
    u.mem_write(0x7ded30,world.read(0x7ded30,0x190))
    u.mem_write(0xa41788,world.read(0xa41788,0x1d))
    arena=0x30000000
    user,payload,sql_frame,stack,layer,proc,ctx=(arena,arena+0x2000,arena+0x4000,
                                              arena+0x7000,arena+0x8000,
                                              arena+0x9000,arena+0xa000)
    sql_values=[];events=[];sent=[];depth=0;handler_result=0

    def put(at,value,width=8):
        u.mem_write(at,value.to_bytes(width,'little'))

    def get(at,width=8):
        return int.from_bytes(u.mem_read(at,width),'little')

    def ret(value=0):
        sp=u.reg_read(UC_X86_REG_RSP)
        target=get(sp)
        u.reg_write(UC_X86_REG_RAX,value)
        u.reg_write(UC_X86_REG_RSP,sp+8)
        u.reg_write(UC_X86_REG_RIP,target)

    def hook(uc,at,_size,_ctx):
        nonlocal depth
        if at==0x452b60:
            if uc.reg_read(UC_X86_REG_RDI)!=sql_frame-0xd0:
                raise AssertionError('SQL_STATEMENT_CONTEXT')
            sql_values.append(uc.reg_read(UC_X86_REG_RSI));ret()
        elif at in (0x410750,0x410890):
            if uc.reg_read(UC_X86_REG_RDI)!=0x23685e0:
                raise AssertionError('DISPATCH_MUTEX_ADDRESS')
            depth+=1 if at==0x410750 else -1
            events.append(('lock' if at==0x410750 else 'unlock',depth));ret()
        elif at==0xb49750:
            if tuple(uc.reg_read(r) for r in (UC_X86_REG_RDI,UC_X86_REG_RSI,UC_X86_REG_RDX))!=(proc,layer,ctx):
                raise AssertionError('CALLPROC_ARGUMENTS')
            events.append(('handler',depth));ret(handler_result)
        elif at==0xadd2c0:
            # Native session lookup is substituted, not claimed as a proven
            # session lifetime lock. Execute the complete original ACK paths.
            if uc.reg_read(UC_X86_REG_RSI)!=4242:
                raise AssertionError('ACK_CHARACTER_LOOKUP')
            ret(ctx)
        elif at==0x75d4e0:
            # Capture the native call ABI only; do not emulate a socket or
            # assert a real network send. Client reader proof is separate.
            target=uc.reg_read(UC_X86_REG_RDI)
            packet=uc.reg_read(UC_X86_REG_RSI)
            size=uc.reg_read(UC_X86_REG_RDX)
            if target!=ctx or size!=7:
                raise AssertionError('NATIVE_STATUS_SEND_ARGUMENTS')
            sent.append(bytes(uc.mem_read(packet,size)).hex());ret()

    u.hook_add(UC_HOOK_CODE,hook)
    cases=[]
    for balance,earned,used,cost in ((40000,90000,7,30000),
                                    (30000,30000,0,30000),
                                    (10**12,10**12+1,12345,30000)):
        for offset,value in ((0x16e0,balance),(0x16e8,earned),(0x16f0,used)):
            put(user+offset,value)
        for reg,value in ((UC_X86_REG_R13,user),(UC_X86_REG_R15,balance),
                          (UC_X86_REG_RAX,cost),(UC_X86_REG_RBP,stack)):
            u.reg_write(reg,value)
        u.emu_start(0xa41694,0xa416ab,count=30)
        expected=(balance-cost,earned,used+cost)
        if tuple(get(user+x) for x in (0x16e0,0x16e8,0x16f0))!=expected:
            raise AssertionError('NATIVE_SPEND_COUNTERS')
        u.reg_write(UC_X86_REG_RDI,user);u.reg_write(UC_X86_REG_RAX,payload)
        u.emu_start(0x8be6d8,0x8be702,count=30)
        if tuple(get(payload+x) for x in (0x99,0xa1,0xa9))!=expected:
            raise AssertionError('NATIVE_SAVE_FIELDS')
        sql_values.clear()
        for reg,value in ((UC_X86_REG_RBX,payload),(UC_X86_REG_RBP,sql_frame),
                          (UC_X86_REG_RSP,stack)):
            u.reg_write(reg,value)
        u.emu_start(0x53730e,0x537347,count=80)
        if tuple(sql_values)!=expected:
            raise AssertionError('DBAGENT_NAMED_BIND_VALUES')
        cases.append({'before':[balance,earned,used],'cost':cost,'saved_and_bound':sql_values[:]})

    guards=[]
    for layer_field in (0,1,2,15):
        for locking in (0,1):
            for handler_result in (0,7):
                depth=0;events.clear()
                put(layer+0x38,layer_field);put(proc+0x20,locking,1)
                for reg,value in ((UC_X86_REG_R14,layer),(UC_X86_REG_R15,proc),
                                  (UC_X86_REG_R12,ctx),(UC_X86_REG_RBP,stack),
                                  (UC_X86_REG_RSP,stack-0x200)):
                    u.reg_write(reg,value)
                u.emu_start(0xb2e48d,0xb2e4c5,count=80)
                protected=layer_field>1 and locking!=0
                expected=[('lock',1),('handler',1),('unlock',0)] if protected else [('handler',0)]
                if events!=expected or depth!=0:
                    raise AssertionError(('DISPATCH_SCOPE',events,expected))
                guards.append({'layer_field38':layer_field,'map_locking':locking,
                               'handler_result':handler_result,'protected':protected})

    # cmd47 clears each selected pending word and status using only CharIdx
    # and flags. These fields are NOT an operation-specific save receipt.
    put(ctx+0xe8,user);put(proc+8,payload)
    put(payload+10,4242,4)
    pending_offsets=(0x2b7b8,0x2b7c0,0x2b7c8)
    status_offsets=(0x2b7e0,0x2b7e4,0x2b7e8)
    flag_bits=(0x2000,0x200,2)
    put(user+0x2b7f6,0,1)  # skip unrelated client notification service
    ack_cases=[]

    def run_ack(flags):
        put(payload+14,flags,4)
        u.reg_write(UC_X86_REG_RSI,proc)
        u.reg_write(UC_X86_REG_RSP,stack)
        u.emu_start(0x7ded30,0x7ded94,count=120)

    for mask in range(8):
        flags=sum(bit for i,bit in enumerate(flag_bits) if mask&(1<<i))
        for off,value in zip(pending_offsets,(3,4,5)):put(user+off,value)
        for off,value in zip(status_offsets,(11,22,33)):put(user+off,value,4)
        run_ack(flags)
        actual=tuple(get(user+off) for off in pending_offsets)
        statuses=tuple(get(user+off,4) for off in status_offsets)
        expected=tuple(0 if flags&bit else n for bit,n in zip(flag_bits,(3,4,5)))
        expected_status=tuple(0 if flags&bit else n for bit,n in zip(flag_bits,(11,22,33)))
        if actual!=expected or statuses!=expected_status:
            raise AssertionError(('NATIVE_ACK_CLEAR_SEMANTICS',flags,actual,statuses))
        ack_cases.append({'flags':hex(flags),'pending_before':[3,4,5],
                          'pending_after':list(actual),'status_after':list(statuses)})
    # A repeated identical ACK also clears newly set pending state. Therefore
    # merely observing zero native words cannot establish unique completion.
    put(user+pending_offsets[0],1);put(user+status_offsets[0],7,4)
    run_ack(0x2202)
    if get(user+pending_offsets[0])!=0 or get(user+status_offsets[0],4)!=0:
        raise AssertionError('REPEATED_ACK_CLEAR_SEMANTICS')

    # Original Platinum success reply: the handler passes USERCONTEXT*, a
    # seven-byte B7E2 status packet, and byte count 7 to the native sender.
    u.mem_write(stack-0x107,bytes.fromhex('e2b70700100b00'))
    u.reg_write(UC_X86_REG_RBP,stack);u.reg_write(UC_X86_REG_RSP,stack-0x200)
    u.reg_write(UC_X86_REG_R12,ctx)
    u.emu_start(0xa41788,0xa417a5,count=50)
    if sent!=['e2b70700100b01']:
        raise AssertionError('NATIVE_SEVEN_BYTE_STATUS_REPLY')
    return {'status':'PINNED_NATIVE_INSTRUCTIONS_PASS','world_sha256':WORLD_SHA,
            'dba_sha256':DBA_SHA,'accounting_cases':cases,'dispatch_cases':guards,
            'native_wexp_offsets':{'current':'0x16E0','earned':'0x16E8','used':'0x16F0'},
            'packed_body_offsets':{'current':'0x99','earned':'0xA1','used':'0xA9'},
            'dbagent_parameters_1_based':{'WarExpStatus':64,'warExpEarn':65,'warExpUsed':66},
            'dispatch_mutex':'0x23685E0','dispatch_mutex_scope':'GLOBAL_CONDITIONAL',
            'cmd47_ack_cases':ack_cases,
            'owner_queue_conversion':audit_ack_queue(world),
            'uninitialize_boundary':audit_uninitialize_boundary(world),
            'lifecycle_registration':audit_lifecycle_registration(world),
            'native_material_debit':audit_material_debit_and_saved_slot(world),
            'native_consume_call':audit_native_consume_call(world),
            'native_owner_and_reply':audit_native_owner_reuse_and_reply(world),
            'native_save_header':audit_native_save_header(world,dba),
            'cmd47_pending_qword_offsets':[hex(x) for x in pending_offsets],
            'cmd47_status_dword_offsets':[hex(x) for x in status_offsets],
            'cmd47_flag_bits':[hex(x) for x in flag_bits],
            'identical_repeated_ack_clears_new_pending_state':True,
            'native_pending_words_prove_unique_operation_completion':False,
            'native_status_reply_call':{'call_site':'0xA417A0','sender':'0x75D4E0',
                'arguments':['USERCONTEXT*','packet*','7'],
                'observed_original_platinum_reply':sent[0],
                'socket_service_substituted':True,'network_send_tested':False},
            'per_character_lifetime_or_save_fence_proven':False,
            'sql_executed':False,'server_or_client_modified':False}


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--world',required=True,type=Path)
    p.add_argument('--dba',required=True,type=Path)
    p.add_argument('--output',required=True,type=Path)
    a=p.parse_args()
    result=audit(a.world,a.dba)
    a.output.write_text(json.dumps(result,indent=2)+'\n',encoding='utf-8')
    print(result['status']+'; ACCOUNTING_CASES='+str(len(result['accounting_cases']))+
          '; DISPATCH_CASES='+str(len(result['dispatch_cases']))+
          '; ACK_CASES='+str(len(result['cmd47_ack_cases']))+'; SQL_EXECUTED=NO')
