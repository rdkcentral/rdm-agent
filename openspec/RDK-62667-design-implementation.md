# RDM Package Lifecycle Design Plan

## Architect walkthrough: call-ready summary

### A. Problem statement and expectation

**Problem:** RDM can reuse a downloaded package during a repeated request, but
boot-time stale-package cleanup can later remove that package because it is not
in the boot manifest. Archive reuse and lifecycle retention are currently
separate decisions without the proposed common metadata policy.

**Expectation:** a package owner can declare its category, security policy, and
boot-retention policy. RDM evaluates version and validated local artifacts before
network acquisition, and boot cleanup respects retention.

**What we are not proposing:** keeping every package forever, bypassing signature
checks, or disabling explicit uninstall, debug-tool expiry, and version pruning.

### B. Existing behavior versus planned behavior

| Area | Existing behavior / gap | What we plan to implement |
|---|---|---|
| Package identity | Request identity and metadata name can differ; platform-prefixed directory names are used by cleanup | Resolve metadata against the actual bundle identity |
| Metadata | Existing readers use selected fields; no retainOnBoot policy | Parse category, security, retention, and version consistently |
| Same-version request | Archive discovery can skip acquisition; this is not a full installed-state check | Compare versions before acquisition, then validate artifacts and installation state |
| Local reuse | Filesystem check searches the selected mount; selected archive path is not consistently carried forward | Search applicable AC3 cache roots and pass the exact selected archive path |
| Preparation | Filesystem preparation can empty app/cache directories before reuse evaluation | Make the reuse decision before destructive preparation |
| Boot cleanup | Stale-download scan may remove both installation and cache for an app outside the manifest; local CPC code has existing bundle guards | Add retention checks to both installed-app and stale-download cleanup without removing existing guards |
| Secure package | No common metadata-driven AC3 decision in the inspected agent path | Use secure_package for boot/maintenance reuse and no-download rules |
| Reporting | Completion may precede required script results; failures can be masked | Report reused, installed, skipped, or failed only after applicable checks |
| Persistence | Broadband defaults can be RAM-backed; debug executables default to /run/tools | Persist selected cache/metadata and restore volatile runtime files where needed |

### C. Existing flow: why the observed package was deleted

The diagram below follows the supplied device logs. It is not a claim that every
request or every local source revision takes this path.

```mermaid
flowchart TD
    A["Manual package request"] --> B["Archive found: skip network download"]
    B --> C["Continue extraction and validation"]
    C --> D["Later: device reboot"]
    D --> E["Boot manifest contains memcapture"]
    E --> F["URL setup fails; boot run still reaches cleanup"]
    F --> G["Installed-app pass reports no uninstall"]
    G --> H["Stale-download scan finds WNXI11AEI-meminsight"]
    H --> I["Package is outside manifest and not protected in deployed flow"]
    I --> J["Remove install directory, cache, and download-info entry"]
```

**Key distinction:** "already downloaded" means the archive was found at request
time. It does not promise that later boot cleanup will retain it.

### D. Proposed flow 1: acquisition and reuse

Security rules and retention rules are separate. This diagram handles a package
request; the next diagram handles automatic boot cleanup.

```mermaid
flowchart TD
    A["Request: identity, version, execution context"] --> B["Resolve persistent metadata and local state"]
    B --> C{"Metadata usable and identity consistent?"}
    C -- No --> X["Report metadata error; do not activate candidate"]
    C -- Yes --> D{"Boot or maintenance AND secure_package = yes?"}
    D -- Yes --> E{"Matching requested-version cache available?"}
    E -- No --> S["SKIPPED: no download, validation, or activation"]
    E -- Yes --> V["Signature-validate matching local candidate"]
    V --> W{"Required validation succeeds?"}
    W -- No --> F["FAILED: no activation; recovery policy needs approval"]
    W -- Yes --> R["Reuse healthy installation or restore locally"]
    D -- No --> G{"Same installed version and required checks pass?"}
    G -- Yes --> U["REUSED: no network acquisition"]
    G -- No --> H{"Matching usable local cache?"}
    H -- Yes --> L["Validate candidate and install locally"]
    H -- No --> N["Resolve URL; download and validate candidate"]
    L --> P["Required scripts and installation sanity checks"]
    N --> P
    R --> P
    P --> Q{"All required checks succeed?"}
    Q -- Yes --> T["Commit installed metadata; report INSTALLED or REUSED"]
    Q -- No --> F
```

Diagram qualifications:

- The secure boot/maintenance branch is the proposed AC3 precedence, pending
  resolution of the AC3/AC4 conflict.
- Legacy metadata compatibility is handled during resolution. An absent optional
  field is not the same as malformed or identity-conflicting metadata.
- For normal packages, an invalid local candidate may enter approved download
  recovery. Any replacement must independently pass validation.
- Every extraction or validation failure stops that candidate before activation;
  arrows to installation assume the previous operation succeeded.
- Only network acquisition needs URL resolution. Local reuse must not depend
  on the download server being reachable.

### E. Proposed flow 2: automatic boot cleanup

```mermaid
flowchart TD
    A["Installed-app scan OR stale-download scan"] --> B["Resolve metadata for actual bundle identity"]
    B --> C{"Metadata read/parse error?"}
    C -- Yes --> D["Log error; defer automatic deletion"]
    C -- No --> E{"retainOnBoot = true?"}
    E -- Yes --> F["Keep installation, cache, metadata, and info record"]
    E -- No or absent --> G["Continue existing manifest, RFC, and bundle-guard rules"]
    G --> H{"Existing rules require removal?"}
    H -- Yes --> I["Run existing scoped cleanup"]
    H -- No --> J["Keep package"]
```

This guard applies to automatic boot cleanup, not explicit uninstall, debug-tool
expiry, old-version pruning, or failed-staging cleanup. A true retention flag
does not validate the package or authorize activation.

### F. Concrete examples to explain on the call

| Scenario | Expected result |
|---|---|
| meminsight has retainOnBoot=true but is absent from the boot manifest | Boot cleanup keeps its installed directory, cache, and metadata |
| Nonsecure meminsight request repeats version 1.0.0; installation passes checks | Reuse with zero network downloads |
| Nonsecure request changes from 1.0.0 to 1.1.0 or back to 0.9.0 | Select the requested version; use valid matching cache or normal download flow |
| strace/tcpdump has retainOnBoot=true and has not expired | Boot cleanup retains it; restore from persistent cache if runtime binaries were volatile |
| strace/tcpdump reaches its configured expiry | Existing expiry removal still applies |
| Secure root-CA request at boot has a matching persistent cache | Signature-validate and reuse/restore without downloading |
| Secure root-CA request at boot has no matching cache | Proposed AC3 outcome: skipped, with no install-complete notification |
| Metadata says the right version but validation fails | Never report installed success or activate that candidate |

For app, debugtool, and certificate packages, secure_package must be chosen by
security policy rather than inferred from category.

### G. Implementation touchpoints and deliverables

| Change | Main code touchpoint | Observable deliverable |
|---|---|---|
| Metadata contract and lookup | CPC download utilities and header | Typed parsing, defaults, persistent lookup, identity resolution |
| Retention guard | CPC rdmUnInstallApps and rdmDeleteStalePackages | Protected bundle survives boot cleanup |
| Pre-acquisition decision | Agent request handling and download dispatcher | Version/cache evaluation runs before URL dependency or directory emptying |
| Local candidate reuse | Agent download manager plus existing CPC helpers | Exact archive path reused; no unnecessary network request |
| Correct completion/failure | Manager, script-result handling, outer request status | No false install success; failures preserved across bundle requests |
| Category persistence | Storage selection and existing debug/certificate lifecycle integration | Selected cache survives reboot; runtime files can be restored |
| Acceptance coverage | Existing L1/L2 suites and device QA | Request counts, artifacts, failure states, reboot and expiry evidence |

Detailed files and implementation order are listed in Sections 2 and 11. The
cleanup fix is concentrated in CPC utilities; the complete five-AC change also
requires agent integration. No runtime code has been changed for this plan.

### H. Decisions requested from architects

1. Approve separate category, security, and retention fields.
2. Approve persistent metadata location, identity mapping, and trust/precedence
   rules, including how secure policy is available before first download.
3. Confirm AC3 takes precedence at boot: no matching secure cache means no
   download, even though AC4 generally permits download recovery.
4. Define invalid-secure-cache recovery and explicit provisioning permissions.
5. Confirm selected root-CA persistence in NVRAM and debug-tool restoration while
   preserving expiry.
6. Approve external skipped-versus-installed reporting and full agent/CPC scope.

### I. Suggested closing statement

> We are separating acquisition policy from cleanup policy. Version and security
> metadata decide whether to reuse, install locally, download, or skip. The
> retention flag prevents boot manifest cleanup from deleting selected bundles.
> Validation remains mandatory where required, and completion is reported only
> after the applicable checks pass. The remaining architectural decisions are
> metadata persistence/trust and secure-package provisioning/recovery rules.

---

## 1. Goal and scope

Satisfy AC1-AC5 for metadata-driven package evaluation and reuse, and prevent
selected applications, debug tools, and certificates from being deleted by
automatic boot-time manifest cleanup.

Package groups:

- Applications: meminsight and process-monitor.
- Debug tools: strace and tcpdump.
- Certificates: secure-app-ca.

Retention, security policy, package classification, and version selection are
independent concerns. Retaining a package must not bypass required validation.

## 2. Observed problem and current code flow

The supplied boot logs show:

1. Download URL lookup fails before package acquisition.
2. The manifest contains memcapture.
3. The installed-app cleanup pass reports no old packages to uninstall.
4. A subsequent stale-download scan identifies WNXI11AEI-meminsight as absent
   from the manifest.
5. That scan removes its installed directory, download directory, and
   download-info entry.

The log proves that the stale-package cleanup path performed the deletion.
It does not establish whether the deployed build contains every guard currently
present in the local source.

Relevant local implementation:

- [CPC download utilities](cpg-utils-cpc/rdm/rdm_downloadutils.c):
  rdmUnInstallApps and rdmDeleteStalePackages.
- [CPC utility declarations and paths](cpg-utils-cpc/rdm/rdm_downloadutils.h).
- [Request handling](rdm-agent/rdm_main.c).
- [Download dispatch and filesystem preparation](rdm-agent/src/rdm_download.c).
- [Acquisition, extraction, validation, and completion](rdm-agent/src/rdm_downloadmgr.c).
- [Separate version-list management](rdm-agent/src/rdm_downloadverapp.c).

Important existing behavior:

- is_versioned_app selects bundle-specific handling. It does not automatically
  select the separate is_versioned version-list algorithm.
- Existing filesystem preparation can empty installation and download
  directories before metadata-based version evaluation.
- Finding an archive and setting dwld_status is not proof of a healthy installed
  package.
- Existing CPC bundle-preservation checks use metadata-file discovery; they do
  not implement the proposed retention field.
- Debug tools have separate expiry cleanup. Boot retention must not disable it.

See also the earlier
[workflow and AC gap analysis](RDM_VERSIONED_APP_AC_GAP_ANALYSIS.md).

## 3. Metadata contract

### 3.1 Proposed package.json

```json
{
  "name": "meminsight-app",
  "description": "Performance Monitoring tool - meminsight",
  "version": "1.0.0",
  "contents": ["meminsight-app.tar"],
  "size": "72K",
  "installScript": "/etc/rdm/post-services/start_meminsight.sh",
  "installPath": "/media/apps",
  "packageCategory": "app",
  "secure_package": "no",
  "retainOnBoot": true
}
```

This is a metadata example, not a claim that existing consumers support every
field or the supplied script-path convention. In particular, the current CPC
script handler prefixes installScript with app_home; absolute script-path
compatibility must be checked separately before using this example operationally.

### 3.2 Field meanings

| Field | Type and values | Responsibility |
|---|---|---|
| version | Nonempty string | Compare requested, cached, and installed versions |
| packageCategory | String: app, debugtool, certificate | Package classification |
| secure_package | String: yes or no | Security/reuse/acquisition policy required by AC1 and AC3 |
| retainOnBoot | JSON boolean | Protect installation and cache from automatic boot manifest cleanup |

Rules:

- Absent secure_package has effective value no, as required by AC1.
- Absent retainOnBoot preserves existing cleanup behavior and existing bundle
  protections; it must not introduce new deletion behavior.
- Invalid values, malformed JSON, and I/O errors are distinct from absent fields.
  Log and handle them explicitly rather than silently defaulting.
- Category alone does not determine retention or signature policy.
- Version comparison is exact equality for this requirement. Both upgrades and
  downgrades must be supported; do not assume only higher versions are valid.
- Backward-compatible classification for metadata without packageCategory must
  be defined using existing request/category mechanisms before implementation.

### 3.3 Package examples

| Packages | packageCategory | secure_package | retainOnBoot |
|---|---|---|---|
| meminsight, process-monitor | app | Set according to their approved security policy | true when boot retention is required |
| strace, tcpdump | debugtool | Set according to their approved security policy | true |
| secure-app-ca | certificate | yes if governed by AC3 secure-package policy | true |

Do not infer secure_package=yes solely from the package name or category.

## 4. Metadata discovery and persistence

Metadata must be available before acquisition decisions and before cleanup.

Design:

1. Reuse existing persistent app/certificate sidecar locations where applicable.
2. Define a persistent, discoverable metadata location for debug tools.
3. Associate each sidecar with the actual installed bundle identity, such as
   WNXI11AEI-meminsight.
4. Do not equate that identity with JSON name=meminsight-app without an explicit
   producer/consumer mapping contract.
5. Publish installed metadata only after validation and installation succeed.
6. Bind security attributes to validated package contents. Sidecar existence
   alone is not proof of a valid installation.
7. Define deterministic precedence when installed, provisioned, and cached
   metadata coexist. Reject identity/version conflicts explicitly.

Current CPC app/certificate lookup includes:

- /media/apps/etc/apps and /media/apps/etc/certs.
- /nvram/etc/apps and /nvram/etc/certs.
- /etc/apps and /etc/certs fallback locations.

The final metadata location, naming convention, precedence, and trust rules
remain design decisions. A temporary download-directory copy is insufficient
for reliable reboot retention.

If a secure package and all metadata are absent, RDM cannot learn its security
policy from the unavailable archive. Secure-package provisioning must therefore
make the policy available before a download decision.

## 5. Request evaluation and acquisition flow

```text
Parse request and execution context
    -> Resolve metadata and installed state
    -> Compare requested and installed versions
    -> Locate matching cache artifacts
    -> Decide reuse / local install / download / skip / fail
    -> Perform required validation
    -> Install or restore when needed
    -> Run required post-install and sanity checks
    -> Commit metadata and publish final result
```

Constraints:

- Evaluate reuse before URL lookup that is needed only for network acquisition.
- Evaluate reuse before destructive filesystem preparation.
- Keep requested, cached, and installed versions distinct.
- Preserve the selected archive's actual path for extraction and validation.
- Match package identity and requested version, not only a wildcard filename.
- Distinguish boot/maintenance requests from explicit provisioning or recovery
  if their acquisition permissions differ.
- Reuse appropriate existing CPC helpers after reviewing their contracts; do not
  create a parallel incompatible metadata lookup.
- Do not set is_versioned merely to force bundle requests through the separate
  version-list implementation.

Cache lookup must cover the applicable AC3 roots:

- /tmp/rdm/
- /media/apps/rdm/
- /nvram/rdm/

Define a deterministic preference among matching candidates. A corrupt candidate
must never be activated; trying another matching local candidate must still
perform all required checks.

## 6. Proposed decision table

The secure-package rows take precedence for boot/maintenance. Their detailed
failure semantics require owner approval as listed in Section 12.

| Situation | Proposed action |
|---|---|
| Same installed version and all required checks pass | Reuse without network download |
| Matching valid cache; installation absent or needs restoration | Install locally without network download |
| Normal package; requested version differs or no usable artifacts exist | Follow normal acquisition, validation, and installation |
| Secure package at boot/maintenance; matching cache exists | Signature-validate and reuse/install locally |
| Secure package at boot/maintenance; matching cache is absent | Skip acquisition, validation, and activation under AC3 |
| Required validation fails | Never activate the failed candidate; apply the approved recovery policy |

Nonsecure does not mean validation-free. Existing applicable validation and
installation checks remain mandatory.

## 7. Boot retention and cleanup

Apply one consistent retention policy to both:

1. Installed-app cleanup in rdmUnInstallApps.
2. Cache-driven cleanup in rdmDeleteStalePackages.

For retainOnBoot=true, automatic boot manifest cleanup must preserve:

- The installed bundle directory.
- The cached package and required validation artifacts.
- Persistent sidecar metadata and download-info records.

Protection means that absence from the boot manifest alone cannot trigger
removal. It does not establish package validity or activation eligibility.

Retention must not override:

- Explicit uninstall.
- Debug-tool expiry.
- Normal old-version pruning.
- Cleanup of failed staging artifacts.

Proposed error policy: if retention metadata is malformed or unreadable, log
the problem and defer automatic deletion of the affected package. Do not
silently treat a parsing failure as retainOnBoot=false.

Preserve existing bundle guards for backward compatibility. Introducing an
explicit false value does not automatically revoke unrelated existing
protections.

## 8. Category-specific lifecycle

### 8.1 Applications

- Retain selected installations and their caches on persistent storage.
- A retained application is still subject to validation, explicit uninstall,
  and approved version-management rules.

### 8.2 Debug tools

- Retain cache and metadata across reboot.
- Restore binaries locally if their active location is volatile.
- Preserve existing expiry cleanup and its persistent expiry state.
- Do not interpret retainOnBoot as retainForever.

The current default active debug-tool location is /run/tools. Cache retention
alone does not preserve binaries in a volatile runtime directory.

### 8.3 Certificates and root CA

- Persist the selected root-CA signed package and required validation artifacts
  in NVRAM.
- Keep active certificate installation location separate from cache location.
- Reconstruct the active installation locally after boot when needed.
- Do not infer mandatory NVRAM storage for every secure package.
- Define storage capacity, update, and factory-reset policies before coding.
- Do not silently fall back to RAM when mandatory persistence fails.
- Validate using an established trust source, not trust introduced by an
  unvalidated candidate.

Root-CA first provisioning is unresolved when boot-time acquisition of an absent
secure package is prohibited.

## 9. Validation, replacement safety, and reporting

Distinguish these outcomes internally and in logs:

- Reused.
- Installed.
- Skipped because a secure package is unavailable.
- Failed.

A successful skip must not produce an installation-complete event or imply that
an installed package was validated.

Required behavior:

- Propagate extraction, signature, installation, and required script failures.
- Publish completion only after all required checks succeed.
- Preserve earlier failures when processing multiple packages.
- Preserve a known-good installation until replacement succeeds.
- Restrict failure cleanup to the failed candidate/staging artifacts.
- Keep retry acquisition permissions consistent with the original decision.
- Define mandatory versus optional installation scripts and category-specific
  sanity checks.
- Define OSS-build behavior explicitly: AC3 requires signatures for secure
  packages even though existing manager behavior can bypass validation.

Exact result representations and external API/event mappings will be chosen
to fit existing interfaces during detailed implementation design.

## 10. AC traceability and verification

| AC | Design coverage | Required verification |
|---|---|---|
| AC1: Metadata | Typed fields, security default, identity mapping, metadata discovery | yes/no/absent, invalid types, malformed metadata, identity/version mismatch |
| AC2: Version evaluation | Pre-download comparison, healthy same-version reuse | Same version, upgrade, downgrade, invalid installed state |
| AC3: Boot/maintenance reuse | Explicit context, cache lookup, secure skip/reuse | Each cache root; zero network requests for required reuse/skip; required signature validation |
| AC4: Failure handling | No invalid activation, explicit results, safe replacement | Missing artifacts, bad signature, extraction/script failure, interrupted replacement, retry behavior |
| AC5: Coverage | Existing test frameworks and supported request paths | L1/L2 updates, workflow registration, Video/Broadband QA |

Additional retention tests:

- Retained package absent from manifest survives automatic boot cleanup.
- Both installation and cache remain; metadata/download-info remain consistent.
- Unprotected packages retain existing behavior.
- Missing retention field preserves legacy behavior.
- Invalid retention metadata logs an error and follows the approved defer policy.
- Debug-tool expiry and explicit uninstall still work.
- Retention does not disable old-version management or signature validation.

Persistence and regression validation:

- Warm and cold reboot with RAM cleared and network unavailable.
- NVRAM full/read-only and storage-not-ready behavior.
- Manifest App, Debug Tool, RRD Dynamic App, Versioned App, Certificate Bundles.
- Video and Broadband devices and supported build configurations.
- Measure network request counts rather than relying only on skip log messages.
- Verify installed artifacts and completion-event ordering, not only return codes.

Focused automated tests do not by themselves establish completion of all AC5
device QA requirements. Track remaining validation explicitly.

## 11. Implementation sequence and boundaries

1. Finalize metadata schema, identity mapping, persistence locations, and open
   policy decisions.
2. Add typed metadata parsing and persistent lookup with focused tests.
3. Integrate boot retention into both automatic cleanup passes.
4. Add pre-download version/cache evaluation to the actual request path.
5. Integrate validation, safe replacement, and reliable result propagation.
6. Extend L1/L2 tests and run platform persistence/regression validation.

Immediate retention implementation is targeted at
[cpg-utils-cpc/rdm](cpg-utils-cpc/rdm), as selected for the observed cleanup path.
Full AC1-AC5 compliance also requires coordination with the agent request,
dispatch, manager, and test code. Approve that wider implementation scope
before modifying those components.

Do not fix unrelated pre-existing issues or replace the separate version-list
algorithm as part of this design.

## 12. Decisions required before implementation

| Decision | Proposed direction; not yet approved |
|---|---|
| AC3 no-download versus AC4 fallback | Secure boot/maintenance absence follows AC3; normal-package fallback follows AC4 |
| Invalid secure cache at boot | Fail without activation or network recovery; any explicit recovery exception needs approval |
| Secure cache absent, installation present | Follow AC3 skip rule without claiming validated reuse |
| Secure-package first provisioning | Define the approved producer/provisioning path for policy and persistent cache |
| Metadata identity and precedence | Bind sidecar to actual bundle identity and validated contents; define deterministic precedence |
| Legacy metadata without category | Preserve existing classification; specify exact compatibility mapping |
| Debug-tool persistence | Define persistent metadata/cache location and restoration behavior |
| Root-CA scope and storage | Identify selected certificates, NVRAM layout/capacity, update and reset policy |
| Required sanity/script checks | Specify checks per category and mandatory versus optional scripts |
| Skip reporting and OSS builds | Define external skip result and secure signature enforcement |

## 13. Completion criteria

The implementation is complete only when:

- The approved metadata is consumed before acquisition and automatic cleanup.
- Retained packages survive the applicable boot cleanup.
- Version/security decisions comply with the resolved AC rules.
- Failed candidates are not activated and failures are not reported as installs.
- Normal cleanup, explicit uninstall, and debug expiry retain intended behavior.
- Agreed automated tests pass and outstanding device QA is explicitly recorded.

