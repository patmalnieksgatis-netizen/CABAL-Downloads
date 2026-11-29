# Native session reply binding

The operator's active USERCONTEXT profile has vtable 0x10135E8, generation 18
and connection state 5. Its five callback targets and 32-byte code prefixes
are retained in native_owner_operator_receipt_20261129.json. Dynamic user/data
addresses have been normalized. Generation 18 is evidence from that session,
and is never configured as a fixed generation in the implementation.

The original-instruction verifier compares those code prefixes to the matched
executable. It executes the post-unlink state reset and subsequent generation
assignment. Resetting state to zero preserves the generation and data pointer.
New initialization assigns another generation. This establishes reset/reuse
semantics and does not establish an exclusive native lifetime lease.

## Source connection

NativeSession has default implementations of ReplyAbiVerified,
ConnectionForReply and SendRankUpSuccess. Its constructor accepts a native reply
binding with the leased context pointer, readable storage size and native sender.
The provider must supply an actual lifetime lease through HeldSessionMatches.

Before sending, the bound helper checks the observed vtable and callbacks,
the sender's slot, context generation, userdata pointer, account and character.
The source default also checks the operation intent against Owner().
State 5 with a valid socket is the supported active profile. A closed socket
with state 2, 5 or 6 is closed. Inconsistent or unsupported states are Unknown.

The seven-byte success packet is validated before the send call. Original
75D4E0 dispatches through slot 0x168 to UserHandler::UniCastE at B30DE0.
That entry sets encryption mode 1 and jumps to B3E460. The sender returns a
Boolean acceptance result. The binding uses the Boolean ABI, including when
an existing SockHandler hook preserves that ABI. Acceptance is a native
transport result and does not prove that a remote client received the bytes.

A mutable copy protects the staged reply when existing PRE callbacks or encoders
transform the outgoing buffer. Native sender ownership is synchronous.
NativeSession cannot be copied or assigned, preserving its per-operation latches.
A per-session latch consumes the send attempt before invoking native callbacks.
Repeated/reentrant attempts cause no additional send. Identity and connection
are checked after acceptance. Lost acceptance, changed generation and closure
are reported to completion as ambiguous. The existing reconciled-disconnect
path can then perform fresh SQL verification before releasing ownership.

Default builds reject the native reply path. Current host ABI is 0x20261135.

## Verification

Both module variants compile with warnings as errors. The helper/default-session
fixture checks active and closed connections, nine invalid/stale identity or
state inputs, a changed callback, a foreign intent, transport failure, a
generation change during send and reentrant/repeated sending. Its clone fixture
passes AddressSanitizer and UndefinedBehaviorSanitizer. The registered 0BDA
fixture also executes both default NativeSession mutation and default reply
methods through its save ACK, with native data and callback table fixtures.
SQL, acquisition ownership, native item consumption and transport remain
substituted in that integration fixture.

The original-instruction emulator checks the vtable, native reset/reuse writes,
the reply dispatch and encryption-mode argument, the sender's Boolean result
instructions, its closed-socket rejection and state-4 rejection. Native queue
services are substituted. No original native transport call ran on the VM.

## Remaining integration

The actual AcquireSession provider, its lifetime/save exclusion, real owner/rank
loading and native save reservation/publication remain incomplete. The supplied
profile narrows those boundaries and supplies the reply portion. It does not
finish the full provider. Installation readiness remains false.

The complete requested product also includes 316 Mastery definitions at runtime,
point progression, category activation, slot material/timer transactions,
Special Mastery, zone-specific stat effects and client initialization/relogin
synchronization. Those requirements remain outside the completed reply portion.
They must be implemented and tested before declaring Diamond complete.
