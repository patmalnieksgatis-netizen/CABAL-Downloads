# Native save acknowledgement integration

## Source implementation

DiamondNativeSaveAckIngress wraps the original handler in the OTHER procedure
table at opcode 2032. It verifies the original single-handler vector and its
locking flag before startup publication. The native queued context supplies the
connection generation at offset 24. The adapter matches that generation and
the native user address to an owned pending operation. It checks the saved
character in the delivered frame without reading a recycled native user pointer.

The native provider captures save ordering before the original handler clears
its pending fields. The adapter retains the operation lock and a copy of the
18-byte acknowledgement while forwarding the original call. After a successful
native return it invokes completion, which performs fresh SQL reconciliation,
the single reply attempt and lease release. A failed observation, nonzero native
return, or interruption during the original call retains recovery ownership.
Unmatched deliveries continue through the original handler.

InstallNativeRuntime connects rank-up, character uninitialization and the owner
acknowledgement during one pre-dispatch startup boundary. Failed rank-up
registration restores both native handlers. The exported
cabal_diamond_native_install_runtime entry uses this path. The earlier registration
entry remains available for its existing callers. Host ABI is 0x20261131.

## Verification

The registered-handler fixture checks stale generations, native-before-SQL
ordering, a repeated delivery, missing native ordering evidence, a failed native
return, reentrant interruption, and mutation of the original queued buffer.
It also checks startup rollback on a procedure collision and allocation failure.
The fixture passes with strict C++17 flags and AddressSanitizer and
UndefinedBehaviorSanitizer. Native sessions, original handler actions and SQL
readback are substituted in this fixture.

Default and clone shared modules link the combined entry and the real ODBC
implementation with undefined symbols rejected. Both load locally and reject
null hosts. This load test does not start a game server.

The save-lifetime trace profile observes ten original native entries for at most
45 seconds or 40 calls. It records stacks, connection generations, character
fields, pending save fields and acknowledgement routing values. It reads no
password or configuration data. Debugger breakpoints briefly pause the selected
WorldSvr. The original three-site profile remains available.

Five local debugger tests pass against a purpose-built child process. They
exercise both hit limits, idle timeout, failure cleanup, executable mismatch
rejection, and generation/queue snapshot decoding. Every attached test verifies
that the target remains alive and TracerPid becomes zero after detachment.

## Remaining native implementation and target access

AcquireSession still has no implementation for the real WorldSvr. A concrete
NativeSession must acquire actual lifetime ownership, populate current owner
state, apply the committed inventory/WExp change, reserve and publish the native
save, observe every competing save, and release ownership after reconciliation.
ObserveSaveAck is an additional required operation on that provider. Implementing
the acknowledgement wrapper does not supply these methods.

The outgoing cmd46 route and socket-close/reset ownership remain unbound.
The previous operator trace covered character selection and did not hit either
manager removal entry. The successful eight-site read establishes original
entry bytes and map locking flags, but does not establish native lifetime
ownership or save exclusion. The save-lifetime profile is prepared to inspect
the missing save/logout/transport sequence on the actual test VM.

Direct SSH was retried on 28 November 2026 with the local system SSH config
excluded after its file-permission error. The intended endpoint
192.168.56.101 port 22 returned Connection refused. The cloud environment has
no configured outbound identity, secret or portal for that target. Actual
server testing therefore still needs the existing operator SSH relay.

The candidate remains source for offline verification. Its build report has
installation_ready false. No operational installer is included. Rank-up,
mastery effects and relog persistence remain unverified in gameplay.
