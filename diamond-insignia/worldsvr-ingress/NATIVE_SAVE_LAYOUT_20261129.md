# Save layout correction from the operator trace

The received save-lifetime trace completed and detached its debugger. It shows
14 calls, including character selection, transport close and link removal. Its
normalized receipt is save_lifetime_operator_receipt_20261129.json. The original
operator text remains in the execution workspace.

The same native user and character-data addresses were reused with generations
9 and 10. Character identity stayed 16067 while native field +0x1560 changed from
69328 to 123978. At the first uninitialize and character-data reset, all three
native pending save words and their statuses were one. Another reset occurred
after transport close through the manager removal handler. The first wrapper
at user opcode 143 therefore covers only part of this observed lifecycle.

The prior save-buffer check incorrectly treated the first body DWORD as character
identity. Original WorldSvr instructions at 8BE647..8BE654 copy native +0xA24 to
body +0x0D. The first body DWORD is separately copied from native +0x1560. For
IPC46 the body starts at frame +14, so character identity is at frame +27.
Original DBAgent instructions at 53ABF4..53AC1E build its IPC47 acknowledgement
from frame +27 and save flags at frame +0x15FA. Both instruction slices now
execute with different values for the first body DWORD and character identity.

RankUpCompletion now checks frame +27. Its valid-packet fixture uses 69328 in
the first body DWORD and 24055 in the character field. This fixture failed
against the previous implementation. It passes after the correction. A second
case puts the expected identity in the first DWORD and a different identity in
the actual character field, and must retain recovery ownership without a reply.

The observed save pack caller returns to 7DDC0A. The original enclosing routine
constructs IPC42, embeds the common character body at frame +35 and sends through
7E1360. The earlier IPC46 sender is 7E14D0, with its body at frame +14. Original
header construction and the IPC42 send call were checked independently. Future
traces now cover both senders and distinguish the two envelopes. Their snapshots
use the neutral native_field_1560 label. The previously received trace is retained
with that label correction and requires no repeat for the facts already observed.

The capture contains no save-route or acknowledgement breakpoint hit. It confirms
the teardown paths and data reuse above, and does not demonstrate an exclusive
native session hold or a completed Diamond save. The real NativeSession provider,
outgoing save interception and recovery across native teardown remain pending.
Default activation remains disabled. This correction has not been installed on
the test server.
