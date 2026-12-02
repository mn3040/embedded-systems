# Learning Log: Secure MCU / Supplies Authentication Interview Prep

Concept sessions before building an HMAC challenge-response cartridge-authentication
project on an Adafruit Circuit Playground Classic (ATmega32u4).

---

## Session 1: Threat Model (2026-12-01)

### Key takeaways
1. The attacker physically owns both the cartridge and the printer and has unlimited time.
   The worst outcome is **BORE (Break Once, Run Everywhere)**: extract a key once, clone millions.
2. Authentication needs **freshness** (random challenge per session), **data integrity**
   (the MAC covers the ink level and other data), and ideally **protected writes / monotonic state**.
3. **Symmetric (HMAC):** fast and small, but the verifier (printer) holds a secret.
   **Asymmetric (ECDSA):** the printer holds only a CA public key, but it is heavier and Shor-vulnerable.
4. HMAC-SHA-256 fits the ATmega32u4: a few KB of flash, a few hundred bytes of RAM, milliseconds of compute.
5. A secure element protects the key against read-out, physical, side-channel and fault attacks.
   A general-purpose MCU does not.

### Sources
- RFC 2104; FIPS 198-1 (HMAC); FIPS 180-4 (SHA-2)
- NIST SP 800-108r1 (KDFs, key diversification)
- FIPS 186-5 (ECDSA/EdDSA); NIST SP 800-57 Pt 1 Rev 5, Table 2 (comparable strengths)
- ISO/IEC 9798-2 / 9798-4 (symmetric / MAC-based entity authentication)
- NIST SP 800-30r1 (risk assessment vocabulary)
- BSI-CC-PP-0084-2014 (Security IC protection profile); FIPS 140-3 / ISO/IEC 19790
- ATmega32u4 datasheet (Atmel 7766): Features, AVR Memories, Memory Programming → Lock Bits

### Q&A

**Q1. A cloner buys 50 genuine cartridges and 2 printers. What do they try first, and which
outcome hurts HP most?**

*My answer:* Probably the consumable-state attack, to remanufacture ink. The most damaging outcome
is BORE, because breaking one cartridge lets them make false cartridges at scale.

*Correction / model answer:* The conclusion is correct. To strengthen it, walk through the
escalation from cheapest to most expensive:
1. Sniff the cartridge bus (I²C/single-wire) with a logic analyzer to learn the protocol.
2. Try **replay**: record a good exchange and play it back from a cheap MCU. This fails only if the
   printer sends a fresh nonce.
3. Try **unauthenticated writes**: reset the ink/"empty" counter. This fails only if the cartridge
   enforces a monotonic counter or requires authenticated writes.
4. Try an **interposer** that rewrites data that isn't covered by the MAC.
5. **Dump the printer firmware**. If the printer holds a symmetric master key, the game is over.
6. **Lab attacks on the cartridge chip** (decap, glitch, power analysis) to extract its key.

BORE (steps 5–6) hurts most: a refilled genuine cartridge was still an HP sale, but a mass-produced
clone replaces the sale entirely, at near-zero marginal cost.

**Q2. "Diversified per-cartridge HMAC keys mean extracting one key only clones one cartridge, so
we're safe." What's wrong with that?**

*My answer:* If one key is extracted, they can still mass-produce that one key, which lets them
attack data integrity.

*Correction / model answer:* Partly right. There are two flaws, and the bigger one was missed:
1. **The printer must hold `K_master`** to compute `K_cart = KDF(K_master, serial)`. Diversification
   protects against cartridge extraction only. Extract the master from a printer (an easier, less
   hardened target) and you can derive every cartridge key, which is BORE again.
2. "One cartridge" doesn't mean one clone. A single extracted `K_cart` can be copied into millions
   of chips that all claim the same serial. Printers are mostly offline and each one sees only its
   own cartridges, so duplicate-serial detection is weak unless serials are reported back to a
   server or checked against a revocation list.

Fix: put `K_master` in a secure element on the printer side too, or move to asymmetric
authentication so the printer holds no secret.

**Q3. The cartridge passes challenge-response, then sends its ink level in a separate plaintext
message. What attack does this allow, and how do you fix it?**

*My answer:* A refiller can take that ink level and reproduce false states.

*Correction / model answer:* Right idea; name it precisely. It's a **man-in-the-middle / interposer
attack**: a cheap chip between cartridge and printer forwards the genuine authentication untouched,
then rewrites the ink byte to 100%. Entity authentication passed, but the data was never
authenticated. Fixes:
- Put the data **inside the MAC**: `resp = HMAC(K, nonce ‖ cart_id ‖ ink_level)`, so any change
  breaks verification and the nonce binds it to this session.
- Have the cartridge **enforce a monotonic counter** itself, so even an authenticated "set to 100%"
  is refused.

**Q4. Why HMAC over ECDSA on an 8-bit MCU? Then give the strongest argument for ECDSA.**

*My answer:* HMAC is faster, the MCU probably doesn't have a secure element, and the compute time
suits an 8-bit MCU that can only compute for ms.

*Correction / model answer:* "Faster" is right. Two fixes and one missing half:
- Whether a secure element is present is **orthogonal** to the algorithm choice. SEs exist for both
  HMAC and ECDSA (the ATECC608B does ECDSA in hardware), so it isn't a reason to pick HMAC.
- The MCU *can* compute for seconds. The limit is the latency budget (authentication at power-on or
  cartridge insertion should feel instant) plus code size and RAM. HMAC-SHA-256 is a few KB of
  flash, a few hundred bytes of RAM, milliseconds, and needs no big-number library. Software
  ECDSA P-256 on AVR is much larger and takes on the order of a second or more.
- **Missing: the strongest argument for ECDSA is that the printer holds no secret.** It stores only
  the CA public key, so dumping printer firmware gives an attacker nothing to forge with. Bonus:
  per-cartridge certificates make revocation natural. (Counterpoint for session 4: ECDSA is broken
  by Shor; HMAC is not.)

**Q5. The prototype stores the HMAC key in ATmega32u4 EEPROM with lock bits set. "Is the key
secure?"**

*My answer:* No. It needs certs, keys generated internally that can't be read out, side-channel
countermeasures, and hardware monotonic counters.

*Correction / model answer:* Good. The four listed features are right. Two improvements:
- Clarify "certs": **certification** (Common Criteria EAL5+/6+ against PP-0084, FIPS 140-3) is
  independent evidence of resistance. **Certificates** (X.509) are for asymmetric identity. Both
  are relevant, but they are different things; say which you mean.
- Open with *why* it isn't secure on this chip: the Caterina bootloader speaks AVR109, which has
  EEPROM-read commands (check this against the bootloader source); lock bits are a policy bit that
  glitching can defeat; and there's no protection against power analysis of the SHA-256 key
  schedule.
- Also add: tamper sensors/active shield (decapping, glitching), a hardware TRNG (unpredictable
  nonces), and secure factory provisioning (the key never exists in plaintext on the production
  line).
- Close with: "It's a stand-in for a secure element. The README documents exactly what a
  production design adds."

### Weak spots to revisit
- Q2: the printer-side master key is the real single point of failure in symmetric designs.
- Q4: separate "algorithm choice" from "secure storage choice."
