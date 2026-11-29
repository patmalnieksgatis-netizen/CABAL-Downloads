# NativeSession resource mutation connection

NativeSession now implements ApplyCommitted through the native resource mutation
routine. Its provider supplies NativeMutationBinding at construction with the
leased USERDATACONTEXT pointer, readable native storage size and matched native
consumption function. The binding is copied into the session and has no setter.

The default method checks the record's account, character, generation and durable
intent against the session owner and checks HeldSessionMatches before mutation.
It then calls the concrete inventory/WExp implementation and verifies owner
identity again. A per-session attempt flag is set before native notifications.
A reentrant or repeated call consumes no additional items and marks that session
in doubt. Partial application returns false to RankUpCompletion, which retains
the committed evidence and recovery ownership.

Existing providers overriding ApplyCommitted retain their behavior. Providers
using the new default must supply the binding and hold the actual native lease.

## Executed integration fixture

The registered USER 0x0BDA handler now has a test passing through this sequence.

1. Acquire a fixture NativeSession with bounded native data.
2. Return a fixture SQL commit record.
3. Call RankUpCompletion and the inherited NativeSession ApplyCommitted.
4. Perform inventory/WExp mutation through the bound consumption function.
5. Construct and validate an IPC46 packet from the changed native counters.
6. Deliver the native owner save ACK.
7. Check saved-state confirmation, send one success and release the session.

The fixture also exercises partial native consumption and reentrant consumption.
Both leave the operation pending recovery. A later ACK and repeated registered
request produce no additional mutation, reply or release.

SQL execution, session ownership, the original item consumption function and
transport are substituted. This fixture tests the source connection and its
outcomes. It does not demonstrate the original native function operating in a
running WorldSvr.

Both offline module variants compile with ABI 0x20261134. The adapter fixture
passes AddressSanitizer and UndefinedBehaviorSanitizer. Its process-lifetime
native map/recovery fixtures run with leak detection disabled.

## Remaining runtime dependencies

AcquireSession still needs a concrete native owner/lifetime implementation and
real Server01 loading. ReserveSave, PublishSave and ObserveSaveAck still need
native implementations, including hooks on every conflicting save path. Real
reply transport and native rank-state synchronization remain required.

The test VM at 192.168.56.101 port 22 returned Connection refused on 2026-11-29
from both the command sandbox and an escalated check. No deployment or running
game integration was executed. The builder retains installation_ready=false,
native_session_provider_present=false and native_save_routes_connected=false.
