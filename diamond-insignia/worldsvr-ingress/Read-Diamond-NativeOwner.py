"""Read bounded native owner callback profiles from the current WorldSvr."""
import os
import subprocess

WORKER = r'''
import hashlib
import json
import os
from pathlib import Path
import struct
import subprocess

WORLD_SHA="caec7772acd22fd8918cfac386845c644451781e48c51975eaefed334c6705c3"

def need(value, message):
    if not value:
        raise RuntimeError(message)

def collect(read, owner):
    def number(address, size=8):
        return int.from_bytes(read(address, size), "little")
    manager=number(0x234b0c8)
    need(manager, "OWNER_MANAGER_MISSING")
    header=read(manager+8,40)
    root=number(manager+0x10)
    count=number(manager+0x28)
    need(count<=1024, "OWNER_TREE_EXCEEDS_READ_BOUND")
    stack=[root] if root else []
    seen=set()
    sessions=[]
    while stack:
        node=stack.pop()
        need(node not in seen and len(seen)<1024, "OWNER_TREE_CHANGED")
        seen.add(node)
        row=read(node,48)
        left,right=struct.unpack_from("<QQ",row,16)
        stack.extend(child for child in (left,right) if child)
        user=struct.unpack_from("<Q",row,40)[0]
        need(user, "OWNER_CONTEXT_MISSING")
        identity=read(user+0xe4,12)
        generation,data=struct.unpack("<IQ",identity)
        if not data:
            continue
        account=number(data+0x890,4)
        character=number(data+0xa24,4)
        if not account or not character:
            continue
        table=number(user)
        callbacks=[]
        for name,offset in (("handle_close",0x58),("reactor",0x88),
                            ("destroy",0x128),("close_callback",0x138),
                            ("after_owner_unlink",0x150)):
            target=number(table+offset)
            module=owner(target,True)
            need(module is not None, "CALLBACK_OUTSIDE_EXECUTABLE_MAPPING")
            callbacks.append(dict(name=name,vtable_offset=hex(offset),
                                  target=hex(target),module=module,
                                  code=read(target,32).hex(" ")))
        state=number(user+0x104,4)
        need(read(user+0xe4,12)==identity and number(user)==table and
             number(data+0x890,4)==account and number(data+0xa24,4)==character,
             "OWNER_CHANGED_DURING_READ")
        sessions.append(dict(account=account,character=character,generation=generation,
                             user=hex(user),data=hex(data),vtable=hex(table),
                             connection_state=state,callbacks=callbacks))
    need(len(seen)==count and read(manager+8,40)==header, "OWNER_TREE_CHANGED")
    imports=[]
    for name,entry in (("reference_counting_policy",0x4115a0),
                       ("reference_policy_value",0x410520),
                       ("reference_policy_setter",0x410c20)):
        instruction=read(entry,6)
        need(instruction[:2]==bytes.fromhex("ff25"), "PLT_PROFILE_DIFFERS")
        slot=entry+6+struct.unpack_from("<i",instruction,2)[0]
        target=number(slot)
        module=owner(target,True)
        need(module is not None, "IMPORT_OUTSIDE_EXECUTABLE_MAPPING")
        imports.append(dict(name=name,target=hex(target),module=module,
                            lazy_unresolved=(target==entry+6),
                            code=read(target,32).hex(" ")))
    return dict(status="NATIVE_OWNER_READ_ONLY_COMPLETE",
                world_sha256=WORLD_SHA,sessions=sessions,imports=imports,
                game_memory_written=False,native_functions_called=False,
                sql_executed=False,process_paused=False)

def main():
    pid=subprocess.check_output(
        ["supervisorctl","pid","WorldSvr_01_01"],text=True,timeout=15).strip()
    need(pid.isdigit() and int(pid)>1,"WORLD_NOT_RUNNING")
    proc=Path("/proc")/pid
    need(hashlib.sha256((proc/"exe").read_bytes()).hexdigest()==WORLD_SHA,
         "WORLD_PROFILE_DIFFERS")
    mappings=[]
    for row in (proc/"maps").read_text().splitlines():
        parts=row.split(maxsplit=5)
        start,end=(int(value,16) for value in parts[0].split("-"))
        mappings.append((start,end,parts[1],parts[5] if len(parts)>5 else "anonymous"))
    def region(address,size,execute=False):
        for start,end,flags,module in mappings:
            if start<=address and address+size<=end and "r" in flags:
                if not execute or "x" in flags:
                    return module
        return None
    fd=os.open(proc/"mem",os.O_RDONLY)
    try:
        def read(address,size):
            need(0<size<=256 and region(address,size) is not None,
                 "READ_OUTSIDE_MAPPED_RANGE")
            value=os.pread(fd,size,address)
            need(len(value)==size,"SHORT_READ")
            return value
        result=collect(read,lambda address,execute:region(address,32,execute))
        result["pid"]=int(pid)
        print(json.dumps(result,indent=2))
    finally:
        os.close(fd)

if __name__=="__main__":
    main()
'''

def main():
    if os.geteuid()!=0:
        raise SystemExit("ROOT_REQUIRED_FOR_PROCESS_READ")
    result=subprocess.run(["docker","exec","-i","cabal_main","python3","-"],
                          input=WORKER.encode("utf-8"))
    raise SystemExit(result.returncode)

if __name__=="__main__":
    main()
