# RDM Package Lifecycle Design Plan

### A. Problem statement and expectation

**Problem:** RDM can reuse a downloaded package during a repeated request, but
boot-time stale-package cleanup can later remove that package because it is not
in the boot manifest. Archive reuse and lifecycle retention are currently
separate decisions without the proposed common metadata policy.

**Expectation:** a package owner can declare its category, security policy, and
boot-retention policy. RDM evaluates version and validated local artifacts before
network acquisition, and boot cleanup respects retention.

### C. Existing flow: why the observed package was deleted

```mermaid
flowchart TD
    A["Manual package request"] --> B["Archive found: skip network download"]
    B --> C["Continue extraction and validation"]
    C --> D["Later: device reboot"]
    D --> E["Boot manifest contains memcapture"]
    E --> F["boot run reaches cleanup"]
    F --> G["Installed-app pass reports no uninstall"]
    G --> H["Stale-download scan finds WNXI11AEI-meminsight"]
    H --> I["Package is outside manifest and not protected in deployed flow"]
    I --> J["Remove install directory, cache, and download-info entry"]
```

**Key distinction:** "already downloaded" means the archive was found at request
time. It does not promise that later boot cleanup will retain it.

### D. Proposed flow 1: acquisition and reuse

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

### F. Examples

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

## 1. Metadata contract

### 1.1 Proposed package.json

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

