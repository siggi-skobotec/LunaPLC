# Source File Header Convention

## Purpose

This document defines the general convention for source file headers.

Project-specific values such as the project name, copyright holder, license, and AI-assistance notice are intentionally **not** defined here. They must be obtained from the project-specific header configuration referenced by the project's development guidelines.

The purpose of a source file header is to make the following information immediately visible to humans and development tools:

- the project and project version associated with the file,
- the identity of the file,
- the individual file iteration,
- the original creation date,
- copyright and license information,
- and, where required by the project, additional development notices.

The header is metadata. It does not replace source documentation or version-control history.

---

## 1. General Requirements

Every project-owned source file for which the file format supports comments should contain a source file header.

The header shall contain at least:

- project name,
- current project version,
- file name,
- file iteration,
- original creation date,
- applicable copyright information,
- SPDX license identifier.

Additional project-specific fields may be required by the project configuration.

Third-party files must not be modified solely to add this header.

Automatically generated files should not receive manually maintained headers unless the generator itself emits them.

---

## 2. Project Version and File Iteration

The project version and the file iteration are independent values.

Example:

```text
Project:     ExampleProject 1.2.3
File:        Example.cpp
Iteration:   17
```

In this example:

- `1.2.3` is the semantic version of the project.
- `17` is the continuous iteration counter of `Example.cpp`.

The file iteration is **not** part of the semantic project version.

### 2.1 Project Version

The project version follows semantic versioning:

```text
major.minor.patch
```

The source file header shall refer to the current project version under which the file is being created or meaningfully modified.

The project version must be obtained from the project's authoritative version source where one exists.

Do not introduce or maintain a second independent project-version source solely for source file headers.

### 2.2 File Iteration

Every file maintains its own continuous iteration counter.

A newly created file starts with:

```text
Iteration: 1
```

The iteration shall be increased whenever that individual file receives a meaningful revision.

The iteration counter:

- is independent of Git commits,
- is independent of releases,
- is independent of branches,
- does not reset when the project major, minor, or patch version changes,
- and describes the revision history of the individual file only.

Several meaningful revisions made before a Git commit may therefore increase the iteration several times.

A file does not need to have existed in a committed repository state for an iteration to be valid.

Purely mechanical changes that do not alter code, behavior, relevant documentation, or metadata do not require an iteration increase.

Examples include:

- whitespace-only formatting,
- automatic indentation without semantic changes,
- line-ending conversion.

Header and implementation files maintain independent iteration counters.

Renaming or moving an otherwise unchanged file should normally preserve its iteration.

---

## 3. Creation Date

`Created` records the original creation date of the file.

The required format is:

```text
YYYY-MM-DD
```

Example:

```text
Created: 2026-08-27
```

The creation date must not be changed when the file is later modified.

Do not add or manually maintain fields such as:

```text
Modified:
Last Modified:
Last Change:
```

Version control is authoritative for detailed modification history.

If the original creation date of a legacy file cannot be determined reliably, do not invent one. Follow the project-specific migration rule instead.

---

## 4. Copyright and Attribution

Copyright information shall use SPDX-compatible notation where practical.

Example:

```text
SPDX-FileCopyrightText: 2026 Example Corporation
```

A file may contain multiple `SPDX-FileCopyrightText` entries where appropriate.

Existing valid copyright entries must be preserved.

### 4.1 Contributions Do Not Automatically Change Copyright Metadata

Editing a file does not automatically justify adding the editor as an additional copyright holder.

Development tools must not automatically add copyright holders merely because a person modified a file.

Additional copyright entries should only be added when justified by the contribution, applicable project policy, or an explicit request by the contributor or rights holder.

### 4.2 File Contributors

`SPDX-FileContributor` is optional.

It must not be added automatically.

A contributor may add a file-level contributor entry when:

- the contribution is substantial enough to justify explicit file-level attribution, and
- the contributor considers such attribution appropriate.

Example:

```text
SPDX-FileContributor: Jane Doe
```

Existing contributor entries must be preserved.

Minor corrections, formatting changes, small bug fixes, or routine maintenance normally do not require a file-level contributor entry.

Detailed contribution history remains the responsibility of version control.

---

## 5. License

Every applicable project-owned source file shall contain an SPDX license identifier.

Generic form:

```text
SPDX-License-Identifier: {{LICENSE_SPDX}}
```

The concrete license is defined by the project-specific header configuration.

The complete license text should normally be maintained in the repository's canonical license file rather than duplicated in every source file.

---

## 6. AI-Assisted Development Notice

A project may require a notice describing the use of AI-assisted software engineering tools.

The exact wording is project-specific.

If the project configuration defines such a notice, it shall be reproduced as specified.

An AI-assistance notice must not replace human or organizational attribution and should not claim that an AI system is the legal author of the file.

Development tools must not invent an AI-assistance notice when the project does not define one.

---

## 7. Header Files

Header files may use an extended metadata header because they often define the public or internal contract of a component.

Recommended generic form:

```cpp
/*
 * {{PROJECT_NAME}}
 * --------------------------------------------------------------------------
 * Project:     {{PROJECT_NAME}} {{PROJECT_VERSION}}
 * File:        {{FILE_NAME}}
 * Iteration:   {{FILE_ITERATION}}
 * Created:     {{CREATED_DATE}}
 *
 * Description:
 *   {{FILE_DESCRIPTION}}
 *
 * {{PROJECT_ADDITIONAL_NOTICE}}
 *
 * {{COPYRIGHT_LINES}}
 * SPDX-License-Identifier: {{LICENSE_SPDX}}
 * --------------------------------------------------------------------------
 */
```

`Description` should briefly explain the responsibility of the file.

It should describe purpose and architectural responsibility rather than repeat obvious implementation details.

---

## 8. Implementation Files

Implementation files may use a more compact header.

Recommended generic form:

```cpp
/*
 * {{PROJECT_NAME}} {{PROJECT_VERSION}} - {{FILE_NAME}} - Iteration {{FILE_ITERATION}}
 * Created: {{CREATED_DATE}}
 * {{PROJECT_ADDITIONAL_NOTICE}}
 * {{COPYRIGHT_LINES}}
 * SPDX-License-Identifier: {{LICENSE_SPDX}}
 */
```

An implementation file may use the extended form where additional context is useful.

It should not duplicate extensive documentation already present in the corresponding header file without a specific reason.

---

## 9. Other File Types

The same semantic metadata should be retained for other project-owned source formats that support comments, including where applicable:

- C source files,
- assembly files,
- linker scripts,
- Python or other scripts,
- configuration files,
- build-system files.

The exact visual layout may be adapted to the comment syntax and conventions of the file format.

The semantic meaning of the fields must remain unchanged.

---

## 10. Existing and Legacy Files

When modifying an existing file already following this convention:

1. Preserve the original creation date.
2. Preserve existing valid copyright and contributor entries.
3. Update the project version to the current project version where appropriate.
4. Increase the file iteration for a meaningful revision.
5. Preserve the SPDX license identifier unless the licensing of the file has intentionally changed.
6. Apply project-specific required notices.

For legacy files not yet following this convention:

- do not invent historical metadata,
- do not guess previous iteration counts,
- and follow the migration rules defined by the project.

If no reliable previous iteration exists, a project may define the first conversion to this convention as `Iteration: 1`.

---

## 11. Automation and AI Development Tools

Automated development tools shall treat this convention as part of the source-maintenance requirements.

When creating a new project-owned source file, the tool shall:

1. read this convention,
2. read the project-specific header configuration,
3. determine the current project version from the authoritative project source,
4. create the appropriate header,
5. start the file at `Iteration: 1`.

When meaningfully modifying an existing project-owned source file, the tool shall:

1. preserve its original creation date,
2. increment its existing iteration,
3. update the project version where appropriate,
4. preserve existing attribution,
5. never invent new contributor or copyright attribution,
6. preserve the applicable license information.

If required metadata cannot be determined reliably, the tool should report the ambiguity rather than fabricate metadata.

---

## 12. Design Principle

Source file headers shall remain concise, useful, and truthful.

They are intended to identify a file and its project context, not to duplicate the repository history.

In particular:

> Project version describes the software project.
> File iteration describes the individual file.
> Version control describes the detailed history.
> Copyright metadata describes rights, not edit history.
