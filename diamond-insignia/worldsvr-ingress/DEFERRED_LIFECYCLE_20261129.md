# Deferred native lifecycle integration

The source adapter now retains pending cleanup until the save is reconciled
and the original cleanup has actually executed. ABI is 0x20261133. Both host
and provider must be rebuilt together.

## Native contracts checked

The supplied WorldSvr executable has SHA256
caec7772acd22fd8918cfac386845c644451781e48c51975eaefed334c6705c3.

Original registration instructions establish these routes.

| Table | Opcode | Original handler | Locking |
| --- | --- | --- | --- |
| USER | 143 | 0xA4A130 | Existing flag preserved |
| OTHER | 1 | 0x879060 | 1 |
| OTHER | 2 | 0x879520 | 1 |

OTHER23 uses an IPC connection context and resolves the character separately.
It remains outside these direct-user wrappers.

The original queue copies 64 bytes at 0xB2D3E9 through 0xB2D3F4. The queued
context has a user pointer at 0, packet pointer at 8, byte length at 16,
DWORD connection generation at 24 and opaque routing bytes through 63.
The original IPC47 conversion sets the OTHER-table selector at byte 60.
Replay preserves the entire context and makes a native-owned packet copy
through allocator 0xB2C580 before calling queue entry 0xB2D370.

## Behavior

Acquisition registers the native storage address before invoking the session
provider. Native teardown during acquisition cancels before SQL. Teardown
during committed work is copied and deferred. A different generation targeting
the same storage interrupts the operation and keeps recovery ownership.

After the save ACK and fresh SQL verification, accepted cleanup is requeued
through the native dispatcher. Queue acceptance retains the pending entry
until actual delivery, excluding another request at the same native address.
Queue rejection can be retried. Uncertain publication awaits observed delivery
and never republishes the same request automatically. Invalid cleanup capture
retains recovery ownership.

A closed reply connection can finish only after save reconciliation. A failed
send is attempted once. Confirmed disconnection then requires another fresh SQL
verification before release. Teardown before save proof cannot release the lease.

Lifecycle waiting releases its private acquisition boundary before waiting for
the request mutex. This allows native callbacks on the active request to proceed.
Original cleanup runs under the acquisition boundary, preventing acquisition
from reentering native reset.

All three lifecycle routes and the owner save ACK route are installed under the
pre-dispatch startup barrier. Registration failure restores their original
handlers and preserves procedure objects and locking flags.

## Validation

The offline builder compiles default and clone modules with warnings as errors.
Fixtures cover cleanup during acquisition, population and concurrent SQL work,
reentrant acquisition during cleanup, different connection generations,
duplicate cleanup, queue rejection, uncertain publication, actual queue delivery,
ACK failure, and restoration after registration collision.

The queue fixture checks native-owned payload copying, opaque routing preservation,
allocation failure and uncertain publication. The original-instruction emulator
checks both OTHER registrations and the original 64-byte copy instruction sequence.
Native sockets, scheduler and SQL services are substituted in these checks.

The adapter fixture passed AddressSanitizer and UndefinedBehaviorSanitizer with
leak detection disabled for its process-lifetime native map and recovery fixtures.
This does not validate leak behavior in a running WorldSvr.

## Remaining product work

The concrete AcquireSession/NativeSession provider remains absent. It must obtain
the native owner and character state, exclude competing mutations and saves,
load the actual Server01 state, apply committed native debits and WExp changes,
reserve and publish the save, and identify its ACK. These lifecycle wrappers
supply part of that ownership mechanism. They do not supply the provider.

The real native save publication hook is also absent. An exported source helper
returns the queue binding for an exact, pre-dispatch clone host. It does not
activate a provider or install a game module.

On 2026-11-29 SSH from the cloud environment to 192.168.56.101 port 22 returned
Connection refused both inside and outside the command sandbox. The managed
environment lists no configured VPN, outbound identity or secret for that VM.
No running game test or persistent database change was performed.

The build report retains installation_ready=false. A gameplay installation
package cannot be produced from this candidate until the provider and save
routes exist and their integration has been tested.
