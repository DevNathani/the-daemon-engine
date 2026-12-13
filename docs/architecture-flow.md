# Player Interaction & Architecture Flow

This document traces every layer of how a player interacts with **The Daemon (`TheDaemon`)**—from SSH connection and PAM enforcement inside the Docker container through shell startup, filesystem exploration, SUID privilege boundaries, and SQLite progression.

---

## 1. End-to-End Player Architecture Flow

<iframe src="https://mermaid.live/embed?theme=default&look=classic&mode=light#pako:eNqdVm1vGzcM_ivEfSgc1Be_LO1SA-nq2G5jrEmM2Fnb1YWh6mTfLTrpKumcGG3_-0jpznYyDwOWDw5Poh5S5ENS3yOuExH1oqXU9zxlxsFsOFeAfxPJNsJ8nkdBgOn0AgYyE8rNoy8Qx69_zCNrUyitMG9SbR3EBXTxbx79gKHmd8JMtHEIED7ggnRoyWtB_BoGWjmWKdyrlhE5GN-dJ0tke4hA14VQ5MaQiVwraKD5BOIhxOJoPlcTYfLM3Wjt3utVpkDpJtxaMelfwkZYVLjSMBtMWh87ndasVEpIeKvNPTNJplbecrBNxrxVPEnXx_PPIED2OdelcqQ_V6_aceIdOeZaLXuQswdJWhY6sNQG3qxYLlCvdHnRg5YpVYtEaBh0sefF9suXJ0fbS5MlsnvObDp1zMdurJwwjLtsLfw6-I2yQNyWcLz1FdcMB54KfmdhZXRZQGXX6tJwYcHr0VrruNJunJxUZoPhrUFv_gIjIhTeEc1PUyHlbgVRp3rpMB60BKXMMOIWGnEJ3RdNiJfQbZ-ctpuoF6_hRfeke3qKyxZOO6-6KHBo46-CTrt7QimbXV7fzs5etdsYFMESreRmF46tVe8VBsLoEBCjYWKERSYyl2mFOOcYUbDiWykUF03oTwfjMaxk5ngKmBNN2f8gJNc57t6UUtgmki_PmUpQmhiNSiXF7J5lbnEnNtBYytKmGD3rkB77wQoOBJcypBpLKE634yHmWBcuRPprplqFr5uWRI2FFGuk2-10dINGGn-V1i2slmuRnLUfYwdED0_CgPL6fR4VRq_wyhaplhdSOJHA2Rl0fptHP8PJrXJVmZ-Q8ViH79CZQXUE3RQPgh_2kr4XNTj5mKlUGEousRVEmSWwNDqH3XV2mXpq_EqT7elG8fekiIaNxQ-IjSwc1VYiyAwKSscyU8jcOBYPXJaJOEuRjMTurZfemA3_Praob7RSTGSriiZP9b2C-MZHt0c_8BzrIdcJ_IrEeqQ7MZlyMB2Mrkb7BV876sN-I5YY6bT2fLEwYSFcmirA53olXJXVZzt5oaj06rDsI4WGggEsqKoHDAs2gcm0U60hrEtF1dc-U0v9Ap_fy7WEHlwh5hdIMoNX3_M6HPS4o4dCakMJrqS9W8MHbe5swThlVSLbOXNNWGYqaSK3MR4rS59SQIH9E2XsFse7lrQzMlaoPsiJ7RmJJafio8pqlZZozpn0jHq0ewDoRhCHApLxMjR8a7s3rEAnfIYfQwa1o0No77AzlkVAW3kZGk9Oh-UmUOIOYtwqVL4LGKWX_9OjoLZfu9tr7V3yPFPbSwaGHHMCI0_gaWPY0aY6uk_H_hLnQNhBRJ7AxfXliKCe8DMslUXCnFgUgVtP-LgHtcfK-hrbeO5F9y0-Doi1OOYyk0Nj01JHZOh89G58BePLy9Fw3J-NqDaEg22vWjE6fNbB9fEV3nAGtvyaZ9YSM6BRbyMl66ZG3bCu0lBQOFodNvpjJCyTi5Q2Gm0onN0lcufjgetsU-v3fJPqJ2sa61khgDr9OmOhyW8T44fpAmfDgiVrpnzlTC_6cffFS2wtg5tPk9n1Ihc5xwm-tsFRe-z7Vu1TbahqiKOHDJ830PhgtFodUXP00u9iQ5746_oFcqh6XVWeD7USTxN-OLuHTP4Cjbr7J95sX9Kc3VSowXIVfUwKPplcxsU-Pfh3Czi5p36Qefgr8VBPRHwB3T338-YQ2YFIMcXOjWwR6ye5zpE8bOWfbNSaQSFqUAF8VnnMx-OqDkFtfs_7ivP_u2YeoTzi126XInSokvZmr99-SxymuP-Bk3W52aP9WQeQf8NzehJtCnGPgxe7jtfHqi3oGfwMphw7OzoWNaOVyZKoh11WNKMc2zajz-8RjpCcHvOJWLJSOlSUWt_hApcMq45HP5tRwdSfWuf1aXwwrtKot2TSip9_AxI4CBQ" width="100%" height="480" style="border:0" loading="lazy" title="Mermaid diagram" sandbox="allow-scripts allow-same-origin allow-popups allow-popups-to-escape-sandbox"></iframe>

---

## 2. Detailed Sequence Flows

### A. SSH Login & Session Initialization

<iframe src="https://mermaid.live/embed?theme=default&look=classic&mode=light#pako:eNp9VW1v2joU_itH0VSBRAhUV5oWDe6g5GqVoOuFdru6bYVMfCBWHTuzHVo07f72e5zwuqLxATvO85zXxyc_glRzDOLA4vcSVYojwVaG5Y8K6MdSpw3cSrZBU58UzDiRioIpB7PZ5xEwC9ZmHBq32ji4vGy-xd0OJh7mlwuQIhfOQuNDJ-QMc63aqVbLM6whs5mnVWsjQpdGC9qaFMI-VI8rlmPUrg_PGBhrxr0BSetc4holNGb31yP44323ewZ_74S0nrBCt8VHh_1ckbffGxgNPTtaM1OHxhfV2uYL4v09Fg7h22BMxJpalzXs930dY19F-FhUZ_1PHzNtXR_Cgip6eVnjPYzQVMYYBqXLUJFnRkYLZu2LNpyqm2aYPsMn7xZy9ir1Sijb624dDibh3t0MrRVaATVbOeQtMJiSDeQgFESmVFHp8uLEs-8EEQv2ogjk0JA8xBqh8gI2QylrvAfu8ced4-gwpe6vjC4LqKKkZlpdmhTf9vSMsUQttcdavXRRxijnshaUj99qSdHcz5Jp711DcAhL1TyxUVc8rioPC60d7FTfgsHs6vrap6K9rVIiLYXRdFDiL_2qQ7klhyQXtYFn3EDDOk5FWMqS6sBhLRi8MOHm9K55Jo8ZOgqYca3kBu4mX-7veh86nROgly9VTxeuLspCqKiWR3Sk6MfgnU_4Mai5nrTnfkUjlhtgZrV-6D5Br-fVXLyUgjdo45dm84Q2GlJkyTi5uoPKegtSnReSmsbhr-mXiS_Iqkr72-dkmkBp0fhr0ftzOy6kO2KQv63wjlzsWoCvmMrG2ez883xnZhsgSouwk5sP7Y3ho9gng38aFahZR13t7RtGXSRjN4pGipGFG0EYcvReaaN0KIV6trTF11SWHHuZn0SHkGuz9XITQZRpOqyacd5Tmmm6OOG0Umjs_444cOEvb645dN53Or8zthexoTt4BIxmV8lNsi2X4idaqkZbDPO5wSX1L9uKh-7eYdZd_DLragMVc1veKQl2L4H2jlWXoX2gjIbhweUOdXh9cg-uGE0sGCdfk_F8PBgm4yPMUa5TSgjpQzTrxkCDb1R9OODB6-8JHsZyLSGGG3LxBP9RVkErWBnBg9iZEltBjiZn_vFHQOTcf-04LlkpHQGl1s90kEoaoiINfrYCmuX_ap3v2DSqVlkQLxlJ8Of_jYVRIA" width="100%" height="480" style="border:0" loading="lazy" title="Mermaid diagram" sandbox="allow-scripts allow-same-origin allow-popups allow-popups-to-escape-sandbox"></iframe>

---

### B. Key Submission (`unlock` -> `check_and_advance` -> `load_level`)

The `unlock()` Bash function in `/etc/game/.bashrc` wraps `/usr/local/bin/unlock` (symlink to `/opt/game/bin/player/unlock`, mode `111`). `unlock` itself is **not** SUID; it isolates privilege inside two SUID-root child processes (`check_and_advance` and `load_level`).

<iframe src="https://mermaid.live/embed?theme=default&look=classic&mode=light#pako:eNqNVm1z4jYQ_itbTz_YcyaE9HI3wx10EnAS5iAwQJqmTcej2AI0kV9OkkmYm_vvXUk2b4G0_mJJ3tdnn135hxNlMXWajqTfC5pGtMvIXJDkMQV8SKQyASNOVlTYk5wIxSKWk1TBZEE5ByLhksgFFCnPomfXgxdB8vyQ_J2R0ApWFtxGo-FDmqW1yV2v673V6CyoVYj0IiRpHJJ4STBMcLUKfPzcaBzQ62ck1moc3yGnS8rfl-9eaun6koj6nCS0Hj-Z90n89JhaaYtBrd02STfLDOw3c4SfbH5NqBdS1HFJeP2JpfVtUSuyJSvZPCXcnfSuR71R4AMuwt71rfcFBJUZX1J8Ew469iUjMKeqYLHr7Vmz0TXh0QlSRQV8oyu92Qu98vlVFk8JU4rG8ExXbXC_tuDs_BxBJkL6oARLEhrv-zC1aELOcopF_gCzTDybRVzkZ-5k2u3d6h19pRF339TLh0JSccTmi2CKhoRzF-NBGxg54u54JmXt0IeIZ5KatZUGmsbWmLGxsfUHFWy2AiLmy78b_0CrpTHLXzRqFXgIbpQleYFWJjcXtbPzT9qvt2uue9mEy-C6dwu9wSDo9i6mwVuBSdAPOlMwDPNBRpnAUOdkSYvcNz441ShfjYcDyEU2x5pKuL8JxoGBI0WOtX4vW42rLQ0Mu2HP912Oh_3-5UXn2_7XrfrSV6bgt41ACfcOTzpZim2uCk4Uy1L5CzxkBSwwcgwEGRevtoJRCwqmHSpGUY61wNnAUNzkfjjUEp2Fng4GAiNbAWA2VfYHCtkZP4ymwzChSZTkLku1Gd90g119-uhtdDV6xk_CZEJUtNh8-m8Aj4N4tit0CMh7gUjqPqrAWQNk43k_mN6spIuu-OkaMsOk45hBrV2KfGjZs9Bsj_sp7Q4u_nSNvLdjHM2tqx3OOJlDC9yUvpSjs41ZvNq1d9zF3aiLPbKh-SSYVvGWraEXaz96Y1NvnfrAiVRhkcdEfzk5OXkHsdtJMJ7iazoEM8ek1AQGt2oov2rHN32Io40l9J0UOsPBoDf9P8Q4PUiMdltfPM3NaLTDcHML2SnoI20aON52bWjVMo4riqSBEo4Nom5pY53QnoX3Rshe14q_toAdXOHlaan6RALnqNjtjLk4PFaSroOlVqHUaFkRDOqzy8Z3l0woTkX6rUr0wAZfVG2GOV1SeOjAe2QNMVcyYLKHYpicHiv4UW92wYWDqhB0ztidifRsWCongu6YryQZVRlysifyim498FgMLrzjgZqKyzkOot2E1QUTWG5TC8t-XMGtYldpzyGL42G3uQmiGk3uAn24Mp2kNlsNovqB6P893gsWKJYBlEMtRpy6efr0TCoxs-ebBgKOkf2LKvfoCawOUiFo1-22w1bqIYHv6CkJVyIfEtz5fjOQrDYaSlRUN9JqUiJ3n538DpI9R9jTOekSLRgwvkTHkTYxZJFzg_fwb-qPzlPK23Bi8XSac0JevvxL0k1Ntw" width="100%" height="480" style="border:0" loading="lazy" title="Mermaid diagram" sandbox="allow-scripts allow-same-origin allow-popups allow-popups-to-escape-sandbox"></iframe>

---

### C. Level Reload (`reload` -> `reload_level` -> `load_level`)

Players can reset a broken or modified workspace back to its clean template via `reload`:

<iframe src="https://mermaid.live/embed?theme=default&look=classic&mode=light#pako:eNptkl9r2zAUxb_KRYyRMhvXMCgYloctgQ2yPyTsZcsIqnwTi1xL2pWUtJR-90m2x7K2ejq6-p0r6UgPQtkWRSM8_o5oFC60PLDstwbSkCpYhm8k75HHipMctNJOmgCbDolAengvfQeMZGU7u4IzS-de4tcDkQ0jC7O6rgsw1pSb758WV88dq4nP9I7whASzjMLbm7pO_OgYz1fO58OBmqn7uDaU0tK4dwNV9FyRVZKqW22qS3RELtg1eksnTP0kQd71pCUcMESdrlkl4c6DfGJfDea95WMK4w3gHarT7N8NCvgZPfKvyba6NLG_NwpKJhcWUJYtEgZMwtiStDn6JPFOUWzxXZczL-egOns2UK5H3dsWbq6v82TzYfll-X8IUz63UVPQBlSb-sFWvPr49fNyK15kdzvGPaPvpvhfp0p0rQy4c2x7F0QhDqxb0QSOWIgeuZd5-iBCh33-WS3uZaQMkrXHVFAkvddKPBYivfIPa_u_brbx0IlmL8nj4x8tQNrI" width="100%" height="480" style="border:0" loading="lazy" title="Mermaid diagram" sandbox="allow-scripts allow-same-origin allow-popups allow-popups-to-escape-sandbox"></iframe>

---

### D. Final Hint Request (`giveup`)

`/usr/local/bin/giveup` (symlink to `/opt/game/bin/player/giveup`, SUID `4711`) reveals the current level's final hint at the cost of earning `0` points for that level:

<iframe src="https://mermaid.live/embed?theme=default&look=classic&mode=light#pako:eNp9U2Fv2jAQ_SsnfwIpI0WaNAmJVtCkXbQCFVBN3ZiQiY_EWmJntgNCVf_7LhhGO8b85c7n87vze-cXlmqBrMcs_qpRpRhJnhleLhTQ4qnTBh4LvkPjIxU3Tqay4srBvdxgXQG3kHmvNXtKIvj4qdttn2dHwyYz3HATZrzEUKz2tiNWC-WzfZ0P19ceuHeA9Yc-9uYwEaicXO_AIC-gtmhgIzlk6GopWu2QnGq7d98BEIKv04MFGxiEna7B1gdn23TqNJhagculvYHWLlTtJvdCjwu2WzAIyT6TbalwDESZVBteSAF8pY2zsJUu1_WegzTnKkPb_utV0bAHw_g-GUMyGsVRMpjH_8i4Q5fmUOAGiwBSXVYFOhSBj4AiOgPgSvj9MtXKEUedtVS8WOZSuYOqhTtdhn4fuj5-Vm46eXgYDm6_nB2_I_F7Mr6b_IBnoi_nGyR4UkTs3pRwOcJe6yOLWFhshovQfK8XGnh6jIgIqIzODFoLs3hOQE1Cv0uv5tYt60pwqtHvdDrw9XM8jfej0FDRv7mAmoxn8XROZj4h5VeltFZqZaF1vBkcKT7V-vOY_lUATpbYvgB-OxmNkvn_GIukrciFB18jsQVJFsBJJa_hgl1BpWlrYU0T1UzjgasjiUqwgGVGCtZzpsaAlWhK3mxfGFFeNt9a4JrXhaPEQuufFEiJNStT9how-pbftC6Pt42us5z11pzEef0NuRJSJg" width="100%" height="480" style="border:0" loading="lazy" title="Mermaid diagram" sandbox="allow-scripts allow-same-origin allow-popups allow-popups-to-escape-sandbox"></iframe>

---

## 3. Privilege & Database Interaction Summary

Every database-touching action flows through root-owned SUID binaries (`4711`) using `game/lib/db.c` (SQLite `WAL` mode, `5000 ms` busy timeout, `PRAGMA foreign_keys=ON`):

| Component | Mode | Caller Validation | SQLite Tables Read / Written |
|---|---|---|---|
| `unlock` | `111` (Non-SUID) | `getuid()` / `getpwuid()` | None directly (delegates via pipe/fork to `check_and_advance` & `load_level`) |
| `check_and_advance` | `4711` (SUID `root`) | `argv[1]` must match `getpwuid(getuid())` | Reads `progress`, `levels`; writes `progress`, `submissions` inside `BEGIN IMMEDIATE` |
| `load_level` | `4711` (SUID `root`) | `argv[1]` must match `getpwuid(getuid())` | Reads `progress`, `levels`, `level_content` |
| `reload` (`reload_level.c`) | `111` (Non-SUID) | `getuid()` / `getpwuid()` | None directly (executes `load_level`) |
| `giveup` | `4711` (SUID `root`) | `getuid()` / `getpwuid()` | Reads `progress`, `levels`, `level_content`; writes `progress`, `submissions` inside `BEGIN IMMEDIATE` |
| `game_complete` | `111` (runs under `load_level` SUID) | `argv[1]` must match `getpwuid(getuid())` | Reads `progress` |
| `get_level` | `4711` (SUID `root`) | `getuid()` / `getpwuid()` | Reads `progress` |
| `get_level_name` | `4711` (SUID `root`) | `getlogin()` / `$USER` | Reads `progress`, `levels` |
| `instructions` | `755` (Non-SUID) | None | None (static stdout presentation) |
