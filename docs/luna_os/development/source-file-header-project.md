# LunaPLC Source File Header Configuration

This file supplies the LunaPLC-specific values used together with:

```text
docs/luna_os/development/source-file-headers.md
```

The generic rule defines behavior.
This file only provides LunaPLC-specific values and explicit overrides.

---

## Project Values

```text
PROJECT_NAME          = LunaPLC
COMPANY               = SkoBoTec UG
COPYRIGHT_HOLDER      = SkoBoTec UG
LICENSE_SPDX          = Apache-2.0
DEFAULT_CONTRIBUTOR   = none
```

The current project version must be taken from LunaPLC's authoritative project-version source.

Do not maintain a separate project version solely for source file headers.

---

## AI-Assistance Notice

```text
AI_ASSISTANCE_NOTICE = Developed with AI-assisted software engineering tools.
```

This wording should be used unchanged where the generic header convention requires the project-specific AI-assistance notice.

---

## Copyright

New LunaPLC-owned files shall use:

```text
SPDX-FileCopyrightText: {{CREATED_YEAR}} SkoBoTec UG
```

Existing valid copyright entries must be preserved according to the generic header convention.

No personal copyright or contributor entry shall be added automatically.

---

## Contributor Policy

LunaPLC defines no default `SPDX-FileContributor`.

```text
DEFAULT_CONTRIBUTOR = none
```

Contributors may add their own `SPDX-FileContributor` entry when permitted by the generic source-file-header convention.

---

## Preferred Header Template for Header Files

```cpp
/*
 * LunaPLC
 * --------------------------------------------------------------------------
 * Project:     LunaPLC {{PROJECT_VERSION}}
 * File:        {{FILE_NAME}}
 * Iteration:   {{FILE_ITERATION}}
 * Created:     {{CREATED_DATE}}
 *
 * Description:
 *   {{FILE_DESCRIPTION}}
 *
 * Developed with AI-assisted software engineering tools.
 *
 * SPDX-FileCopyrightText: {{CREATED_YEAR}} SkoBoTec UG
 * SPDX-License-Identifier: Apache-2.0
 * --------------------------------------------------------------------------
 */
```

Existing additional SPDX attribution lines shall be preserved where applicable.

---

## Preferred Header Template for Implementation Files

```cpp
/*
 * LunaPLC {{PROJECT_VERSION}} - {{FILE_NAME}} - Iteration {{FILE_ITERATION}}
 * Created: {{CREATED_DATE}}
 * Developed with AI-assisted software engineering tools.
 * SPDX-FileCopyrightText: {{CREATED_YEAR}} SkoBoTec UG
 * SPDX-License-Identifier: Apache-2.0
 */
```

Existing additional SPDX attribution lines shall be preserved where applicable.

---

## LunaPLC-Specific Overrides

No additional LunaPLC-specific overrides currently apply.

Where this file is silent, follow:

```text
docs/luna_os/development/source-file-headers.md
```
