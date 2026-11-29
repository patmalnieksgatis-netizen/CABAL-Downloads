# Native committed resource mutation

DiamondNativeCommittedMutation implements the native inventory and WExp part
of ApplyCommitted. The default build rejects mutation. Clone builds require
the caller to hold the real NativeSession lifetime and mutation lease and to
have verified the exact executable and live B0/999 item catalog.

The matched WorldSvr Platinum call at 0xA41694 through 0xA416CD supplies the
original consumption routine at 0x846E20 with these arguments.

| Argument | Value or representation |
| --- | --- |
| Native data | USERDATACONTEXT pointer |
| Reason | 0xC834 |
| Item | 33554961 |
| Mode | 1 |
| Required count | DWORD 100 in R8D |
| Selected slots | Array of WORD native inventory indexes |
| Slot count | Seventh argument, stack DWORD |

The original instructions update current WExp at 0x16E0 and used WExp at
0x16F0 before invoking consumption. Earned WExp at 0x16E8 is preserved.
The implementation follows that ordering.

Before mutation it validates the native character, the three before counters,
the 30000-WExp transition and all occupied native inventory rows against the
SQL commit record. Native rows have a 48-byte stride at 0x6508. Their persisted
projection matches original serializer 0x8BDE3B through 0x8BDE70.

Selected slots must match committed physical slots and serials. Planned debit
must match native consumption order. The projected partial-stack delta must
equal the entire committed after-inventory blob before native code runs.
The current SQL backend rejects whole-stack removal. This helper follows that
supported input range.

After original native consumption returns, the full inventory and WExp ledger
must equal the committed after-state. A native exception, incomplete debit,
unrelated item change or unexpected WExp change returns RecoveryRequired.
Already changed native values remain owned by the caller's recovery path.
The helper performs no retry, rollback, save publication or success reply.

## Checks completed

The emulator executes the original Platinum caller and verifies all seven
arguments and the original WExp writes. The consumption routine itself is
substituted in this check.

The C++ fixture checks a successful partial debit with another unchanged
stack, repeated application, ten invalid before-state/plan cases, four native
failure outcomes and bounded input storage. It specifically rejects a forged
50/50 split that conflicts with native consumption order. The fixture passes
AddressSanitizer and UndefinedBehaviorSanitizer.

The offline module builder links this implementation into both modules and
executes its clone fixture. The default mutation-disabled path is also checked
with the same fixture compiled without the clone macro.

## Integration still required

NativeSession now calls this helper from its default ApplyCommitted implementation
using a constructor-supplied NativeMutationBinding. The current connection is
described in NATIVE_SESSION_MUTATION_20261129.md. A concrete acquisition provider
with a real owner lease remains absent. Save reservation,
publication hooks, rank-state loading and native progression synchronization
remain required. An offline helper test does not establish game compatibility
or allow installation_ready to become true.

The existing test VM SSH endpoint has remained inaccessible from the cloud
environment. No real native consumption routine was called on that VM and no
game data was written by these tests.
