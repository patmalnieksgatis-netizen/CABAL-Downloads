# Current native owner callback profile

The received 2026-11-29 save-lifetime trace is retained as the starting evidence.
It already shows the original reset paths and reuse of the same native storage
across different connection generations. Another copy of that trace is unnecessary.

The exact binary's close chain includes native virtual callbacks that the trace
does not resolve. B3CD90 invokes B3F6A0 before logging connection history.
B3F6A0 calls virtual slots 0x88 and 0x138, invokes a callback from native +0xB8
when present, and ultimately closes the ACE socket stream. The 879520 owner
unlink handler calls virtual slot 0x150 after unregistering and resetting the
native data. B2D0E0 builds OTHER2 and queues its native owner context with the
connection generation.

The exact executable also imports ACE reference-counting policy APIs. Import
presence alone establishes neither that the current handler enables reference
counting nor that it preserves the separate USERDATACONTEXT storage.

Read-Diamond-NativeOwner.py reads the current registered owner tree and the
actual vtable targets for slots 0x58, 0x88, 0x128, 0x138 and 0x150. It reads
the resolved policy API entry code as data. It never invokes those APIs.

The owner tree location and shape are reused from the existing matched
Read-Guardian-SlotState.py reader at manager pointer 0x234B0C8. Context identity,
tree header and count are checked again before returning results. Reads are
bounded to readable mappings. Callback targets must belong to executable
mappings. The reader verifies the WorldSvr executable hash.

Run while the test character is logged in. The command is a read-only evidence
collection step. It does not install or activate Diamond. An empty sessions
array means that no active owner was captured.

The five local fixtures cover normal capture, a concurrent generation change,
an invalid callback mapping, a cyclic owner tree and an empty pool. The
reader has not run against the operator's current VM from this cloud session.

The profile is needed to determine which real callbacks govern native object
and data lifetime. It does not itself prove a lifetime lease, exclusion of all
competing saves or a finished NativeSession acquisition implementation.
