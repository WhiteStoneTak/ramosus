"""Ramosus Studio (docs/ramosus/STUDIO_SPEC.md) source contracts."""
from pathlib import Path
import re
import unittest

REPO = Path(__file__).resolve().parents[2]
RAMOSUS = REPO / "linux/ramosus"


class StudioHandoffContractTest(unittest.TestCase):
    """ST3 Handoff Bundle: rule-based, sanitised, no network, no AI."""

    CORE = RAMOSUS / "ramosus_studio_handoff_core.h"

    @staticmethod
    def sensitive_names(text):
        body = re.search(r"SensitiveParam\(std::string_view name\).*?"
                         r"kNames\[\] = \{(.*?)\};", text, re.S)
        return set(re.findall(r'"([^"]+)"', body.group(1)))

    def test_secret_param_list_matches_share_sanitiser(self):
        share = (RAMOSUS / "ramosus_share_core.h").read_text()
        core = self.CORE.read_text()
        self.assertEqual(self.sensitive_names(core),
                         self.sensitive_names(share))
        for prefix in ('"x-amz-"', '"x-goog-"', '"utm_"'):
            self.assertIn(prefix, core)

    def test_markdown_always_sanitises(self):
        core = self.CORE.read_text()
        body = core[core.index("inline std::string ToMarkdown("):]
        self.assertIn("Sanitize(raw)", body[:400])

    def test_core_is_pure(self):
        core = self.CORE.read_text()
        includes = re.findall(r'#include "([^"]+)"', core)
        for inc in includes:
            self.assertTrue(inc.startswith(("base/strings/", "url/")), inc)
        for banned in ("net/", "content/", "network", "llm", "OpenAI",
                       "Anthropic", "ui/views"):
            self.assertNotIn(banned, "\n".join(includes))
        self.assertNotIn("WriteFile", core)

    def test_caps_match_spec(self):
        core = self.CORE.read_text()
        self.assertIn("kMaxOuterHtml = 4 * 1024", core)
        self.assertIn("kMaxConsoleText = 1024", core)
        self.assertIn("kMaxConsoleEntries = 30", core)
        self.assertIn("kMaxNetworkEntries = 30", core)

    def test_unit_tests_cover_each_secret_kind(self):
        test = (RAMOSUS / "tests/ramosus_studio_handoff_test.cc").read_text()
        for needle in ("Cookie:", "set-cookie:", "Authorization:",
                       "Proxy-Authorization:", "type=\\\"password\\\"",
                       "access_token", "me:hunter2", "MarkdownGolden",
                       "ChangeKind::kRemoved", "No layout changes"):
            self.assertIn(needle, test)


class StudioWhyContractTest(unittest.TestCase):
    """ST2 Why Inspector: five rule-based diagnoses, pure, no AI."""

    CORE = RAMOSUS / "ramosus_studio_why_core.h"
    TEST = RAMOSUS / "tests/ramosus_studio_why_test.cc"

    def test_core_is_pure_and_rule_based(self):
        core = self.CORE.read_text()
        includes = re.findall(r'#include "([^"]+)"', core)
        for inc in includes:
            self.assertTrue(inc.startswith("base/strings/"), inc)
        # Code only: the header comment states the no-AI decision in words.
        lowered = re.sub(r"//[^\n]*", "", core).lower()
        for banned in ("llm", "openai", "anthropic", "ollama", "prompt"):
            self.assertNotIn(banned, lowered)
        self.assertIn("namespace mori::studio::why", core)

    def test_five_spec_questions(self):
        core = self.CORE.read_text()
        for fn in ("DiagnoseOverflow", "DiagnoseZIndex", "DiagnoseNotCentered",
                   "DiagnoseNotClickable", "DiagnoseCssNotApplying"):
            self.assertIn("inline std::vector<Diagnosis> " + fn + "(", core)
        # Three lines per spec 5.2 plus the "candidate" label.
        for field in ("observation", "contributing", "try_this",
                      "kCandidate"):
            self.assertIn(field, core)

    def test_unit_tests_cover_each_rule_and_negatives(self):
        test = self.TEST.read_text()
        for name in ("OverflowHealthy", "ZIndexHealthy",
                     "CenterHealthyAndUnmeasured", "ClickHealthy",
                     "CssHealthy", "min-width: 0", "Ancestor .card",
                     "has no width", "Transparent .overlay covers",
                     "specificity 0,2,0 beats 0,1,0"):
            self.assertIn(name, test)


class StudioRuntimeContractTest(unittest.TestCase):
    """ST0 runtime: flag off by default, unprivileged in-process CDP client."""

    STUDIO_CC = RAMOSUS / "ramosus_studio.cc"
    STUDIO_H = RAMOSUS / "ramosus_studio.h"

    @staticmethod
    def code(text):
        # Code only: comments may name what Studio refuses to do.
        return re.sub(r"//[^\n]*", "", text)

    def studio_sources(self):
        return sorted(RAMOSUS.glob("ramosus_studio*.cc")) + sorted(
            RAMOSUS.glob("ramosus_studio*.h"))

    def test_flag_declared_and_off_by_default(self):
        header = (RAMOSUS / "ramosus_workspace.h").read_text()
        source = (RAMOSUS / "ramosus_workspace.cc").read_text()
        self.assertIn("BASE_DECLARE_FEATURE(kRamosusStudio);", header)
        self.assertRegex(
            source,
            r"BASE_FEATURE\(kRamosusStudio,\s*base::FEATURE_DISABLED_BY_DEFAULT\);")
        self.assertNotRegex(source, r"kRamosusStudio,\s*base::FEATURE_ENABLED")
        cc = self.STUDIO_CC.read_text()
        self.assertIn("base::FeatureList::IsEnabled(kRamosusStudio)", cc)

    def test_entry_points_check_the_flag(self):
        cc = self.code(self.STUDIO_CC.read_text())
        for fn in ("void SetStudioOn(", "void ToggleStudio(",
                   "void AttachStudioWindow(",
                   "base::CallbackListSubscription AddStudioChangedCallback("):
            body = cc[cc.index(fn):]
            body = body[:body.index("\n}\n")]
            self.assertIn("StudioEnabled()", body, fn)
        commands = (RAMOSUS / "ramosus_commands.cc").read_text()
        self.assertIn("if (studio::StudioEnabled())", commands)

    def test_client_permissions_are_false(self):
        cc = self.code(self.STUDIO_CC.read_text())
        self.assertIn("public content::DevToolsAgentHostClient", cc)
        for method in ("IsTrusted", "MayReadLocalFiles", "MayWriteLocalFiles",
                       "AllowUnsafeOperations"):
            self.assertRegex(
                cc, r"bool %s\(\) override \{ return false; \}" % method,
                method)

    def test_no_remote_debugging_anywhere_in_studio(self):
        for path in self.studio_sources():
            text = path.read_text()
            code = self.code(text)
            for banned in ("remote-debugging", "--remote-debugging-port",
                           "StartRemoteDebuggingServer",
                           "StartRemoteDebuggingPipeHandler",
                           "RemoteDebuggingServer", "IsTrusted() override "
                           "{ return true"):
                self.assertNotIn(banned, code, f"{path.name}: {banned}")
            self.assertNotRegex(
                code, r"AllowUnsafeOperations\(\)\s*override\s*\{\s*return\s+true",
                path.name)
            for flag in ("disable-web-security", "ignore-certificate-errors",
                         "no-sandbox", "disable-site-isolation"):
                self.assertNotIn(flag, code, f"{path.name}: {flag}")

    def test_may_attach_consults_target_decision(self):
        cc = self.code(self.STUDIO_CC.read_text())
        client = cc[cc.index("class StudioSession::Client"):]
        client = client[:client.index("\n};\n")]
        self.assertIn("bool MayAttachToURL(const GURL& url, bool is_webui) "
                      "override", client)
        self.assertIn("!is_webui", client)
        self.assertIn("may_attach_.Run(url, is_webui)", client)
        # The session's callback is the tab helper's policy, which decides
        # with DecideTarget (and the DevTools availability policy).
        policy = cc[cc.index("bool MayAttachToURL(const GURL& url, bool is_webui) {"):]
        policy = policy[:policy.index("\n  }\n")]
        self.assertIn("ShouldBeOn(", policy)
        should = cc[cc.index("bool ShouldBeOn(const GURL& url) {"):]
        should = should[:should.index("\n  }\n")]
        self.assertIn("DecideTarget(url, RulesFor(profile))", should)
        self.assertIn("IsInspectionAllowed(profile, url)", should)
        self.assertIn("SchemeIsHTTPOrHTTPS", should)

    def test_attaches_in_process_only(self):
        cc = self.code(self.STUDIO_CC.read_text())
        self.assertIn("content::DevToolsAgentHost::GetOrCreateFor(web_contents_)",
                      cc)
        self.assertIn("AttachClient(client_.get())", cc)
        self.assertIn("DetachClient(client_.get())", cc)
        # Posted work holds weak pointers, never raw `this`.
        for match in re.finditer(r"PostTask\((.*?)\);", cc, re.S):
            self.assertNotIn("base::Unretained", match.group(1))


class StudioInspectorContractTest(unittest.TestCase):
    """ST1 Visual Inspector: temporary CSS overrides only, undoable."""

    CC = RAMOSUS / "ramosus_studio_inspector.cc"
    H = RAMOSUS / "ramosus_studio_inspector.h"
    # The pure part (guards, stylesheet text, history), unit tested in
    # tests/ramosus_studio_test.cc.
    CORE = RAMOSUS / "ramosus_studio_inspector_core.h"

    @staticmethod
    def code(text):
        return re.sub(r"//[^\n]*", "", text)

    def cdp_methods(self):
        # Every CDP command or event name the inspector mentions.
        return set(re.findall(r'"((?:DOM|CSS|Overlay|Page|Runtime|Input|'
                              r'Emulation|Network|Fetch|Target|Browser|'
                              r'Storage|IO)\.[A-Za-z]+)"',
                              self.code(self.CC.read_text())))

    def test_page_changes_only_through_css_inspector_stylesheet(self):
        methods = self.cdp_methods()
        self.assertIn("CSS.createStyleSheet", methods)
        self.assertIn("CSS.setStyleSheetText", methods)
        # Nothing that writes the DOM, the inline style, other stylesheets,
        # or runs script in the page's own world.
        for banned in ("DOM.setAttributeValue", "DOM.setAttributesAsText",
                       "DOM.setOuterHTML", "DOM.removeNode",
                       "DOM.setNodeValue", "DOM.setNodeName", "DOM.moveTo",
                       "DOM.setFileInputFiles", "CSS.setStyleTexts",
                       "CSS.addRule", "CSS.setRuleSelector",
                       "CSS.setEffectivePropertyValueForNode",
                       "Runtime.evaluate", "Runtime.compileScript",
                       "Page.setDocumentContent", "Page.navigate",
                       "Page.addScriptToEvaluateOnNewDocument",
                       "Input.dispatchMouseEvent", "Input.dispatchKeyEvent",
                       "Fetch.enable", "Network.enable"):
            self.assertNotIn(banned, methods, banned)
        cc = self.code(self.CC.read_text())
        # Studio's own sheet, never the default one DevTools also uses.
        sheet = cc[cc.index('"CSS.createStyleSheet"'):][:200]
        self.assertIn('.Set("force", true)', sheet)

    def test_script_runs_only_in_an_isolated_world(self):
        cc = self.code(self.CC.read_text())
        self.assertIn('"Page.createIsolatedWorld"', cc)
        self.assertIn('.Set("grantUniveralAccess", false)', cc)
        self.assertNotIn('"grantUniveralAccess", true', cc)
        resolve = cc[cc.index('"DOM.resolveNode"'):][:300]
        self.assertIn('"executionContextId"', resolve)
        # The function only reads: no DOM writes, storage or network.
        js = cc[cc.index('kDescribe[] = R"JS('):cc.index(')JS";')]
        for banned in ("setAttribute(", "removeAttribute", ".style.",
                       "innerHTML", "appendChild", "fetch(", "XMLHttpRequest",
                       "localStorage", "document.cookie", "eval("):
            self.assertNotIn(banned, js, banned)

    def test_no_file_writes_or_network(self):
        for path in (self.CC, self.H, self.CORE):
            code = self.code(path.read_text())
            for banned in ("base::WriteFile", "base::File(", "base::File ",
                           "CreateDirectory", "ImportantFileWriter",
                           "file_util", "base/files/", "net/",
                           "network::", "URLLoader"):
                self.assertNotIn(banned, code, f"{path.name}: {banned}")

    def test_undo_stack_and_before_after(self):
        header = self.CORE.read_text()
        self.assertIn('#include "chrome/browser/ui/views/ramosus/'
                      'ramosus_studio_inspector_core.h"', self.H.read_text())
        for decl in ("class OverrideHistory", "bool Undo();", "bool Redo();",
                     "bool CanUndo() const", "bool CanRedo() const",
                     "kMaxUndoSteps", "bool Set(const StyleOverride& change, "
                     "bool new_step = true);"):
            self.assertIn(decl, header)
        core = self.code(self.CORE.read_text())
        self.assertIn("undo_.push_back(current_)", core)
        self.assertIn("redo_.clear()", core)
        cc = self.code(self.CC.read_text())
        self.assertIn("ui::Accelerator(ui::VKEY_Z, ui::EF_PLATFORM_ACCELERATOR)",
                      cc)
        self.assertIn("ui::EF_PLATFORM_ACCELERATOR | ui::EF_SHIFT_DOWN", cc)
        # Before: the stylesheet is emptied while the history is kept.
        apply = cc[cc.index("void ApplySheet() {"):]
        apply = apply[:apply.index("\n  }\n")]
        self.assertIn("showing_before_", apply)
        self.assertIn("inspector::StyleSheetText(history_.current())", apply)

    def test_overrides_are_cleared_when_studio_turns_off(self):
        cc = self.code(self.CC.read_text())
        self.assertIn("AddWillShutdownCallback(", cc)
        body = cc[cc.index("void OnWillShutdown() {"):]
        body = body[:body.index("\n  }\n")]
        self.assertIn('"CSS.setStyleSheetText"', body)
        self.assertIn('.Set("text", std::string())', body)
        studio = self.code((RAMOSUS / "ramosus_studio.cc").read_text())
        shutdown = studio[studio.index("void StudioSession::Shutdown() {"):]
        shutdown = shutdown[:shutdown.index("\n}\n")]
        # Notified while still attached, before the client detaches.
        self.assertLess(shutdown.index("will_shutdown_callbacks_.Notify()"),
                        shutdown.index("DetachClient(client_.get())"))

    def test_values_cannot_escape_the_rule(self):
        cc = self.code(self.CORE.read_text())
        structure = cc[cc.index("bool HasStructure("):]
        structure = structure[:structure.index("\n}\n")]
        for ch in ("{", "}", ";", "<", "!", "@"):
            self.assertIn(ch, structure)
        self.assertIn('"/*"', structure)
        set_body = cc[cc.index("bool OverrideHistory::Set("):][:400]
        for check in ("IsSafeSelector(change.selector)",
                      "IsSafeProperty(change.property)",
                      "IsSafeValue(change.after)"):
            self.assertIn(check, set_body)

    def test_drag_snaps_to_spacing_scale_and_overlay_is_ramosus_drawn(self):
        cc = self.code(self.CC.read_text())
        self.assertIn("SnapToScale(raw, state_.tokens, kDefaultSnapThreshold",
                      cc)
        self.assertIn("inspector::SpacingTokens(", cc)
        # Chromium's highlight draws nothing; Ramosus paints in Views.
        mode = cc[cc.index('"Overlay.setInspectMode"') - 600:]
        mode = mode[:900]
        for key in ("showInfo", "showRulers", "showExtensionLines"):
            self.assertIn('config.Set("%s", false)' % key, mode)
        for colour in ("contentColor", "paddingColor", "marginColor"):
            self.assertNotIn(colour, cc)
        self.assertIn('"DOM.getBoxModel"', cc)
        self.assertIn('"CSS.getComputedStyleForNode"', cc)
        self.assertIn('"CSS.getMatchedStylesForNode"', cc)

    def test_export_and_flag(self):
        header = self.H.read_text()
        self.assertIn("std::vector<StyleOverride> InspectorOverridesFor(", header)
        self.assertIn("std::string OverridesToCss(", self.CORE.read_text())
        cc = self.code(self.CC.read_text())
        for fn in ("std::vector<StyleOverride> InspectorOverridesFor(",
                   "std::optional<InspectorSelection> InspectorSelectionFor("):
            body = cc[cc.index(fn):]
            body = body[:body.index("\n}\n")]
            self.assertIn("StudioEnabled()", body, fn)
        update = cc[cc.index("void Update(StudioSession* session"):][:400]
        self.assertIn("StudioEnabled()", update)
        self.assertIn("Mode::kDesign", update)
        source = cc[cc.index("void OnDescribed("):]
        source = source[:source.index("\n  }\n")]
        self.assertIn("ParseSourceAttribute(", source)


class StudioWhyRuntimeContractTest(unittest.TestCase):
    """ST2 Why Inspector runtime: rule-based, read-only CDP, undoable Try."""

    CC = RAMOSUS / "ramosus_studio_why.cc"
    H = RAMOSUS / "ramosus_studio_why.h"

    @staticmethod
    def code(text):
        return re.sub(r"//[^\n]*", "", text)

    def cdp_methods(self):
        return set(re.findall(r'"((?:DOM|CSS|Overlay|Page|Runtime|Input|'
                              r'Emulation|Network|Fetch|Target|Browser|'
                              r'Storage|IO|Log)\.[A-Za-z]+)"',
                              self.code(self.CC.read_text())))

    def test_uses_the_rule_based_core_and_no_ai(self):
        cc = self.code(self.CC.read_text())
        self.assertIn(
            '#include "chrome/browser/ui/views/ramosus/ramosus_studio_why_core.h"',
            cc)
        self.assertIn("why::Diagnose(kKinds[i], node)", cc)
        for kind in ("kOverflow", "kZIndex", "kNotCentered", "kNotClickable",
                     "kCssNotApplying"):
            self.assertIn("why::Kind::" + kind, cc)
        lowered = cc.lower()
        for banned in ("llm", "openai", "anthropic", "ollama", "prompt",
                       "gemini", "chatgpt"):
            self.assertNotIn(banned, lowered, banned)

    def test_no_network_or_file_writes(self):
        for path in (self.CC, self.H):
            code = self.code(path.read_text())
            for banned in ("base::WriteFile", "base::File(", "base/files/",
                           "net/", "network::", "URLLoader",
                           "SimpleURLLoader", "fetch(", "XMLHttpRequest",
                           "WebSocket"):
                self.assertNotIn(banned, code, f"{path.name}: {banned}")

    def test_cdp_is_read_only(self):
        methods = self.cdp_methods()
        allowed = {
            "DOM.enable", "CSS.enable", "Overlay.enable",
            "Overlay.setInspectMode", "DOM.getBoxModel",
            "DOM.pushNodesByBackendIdsToFrontend", "DOM.getDocument",
            "CSS.getMatchedStylesForNode", "DOM.resolveNode",
            "Runtime.callFunctionOn", "Runtime.releaseObjectGroup",
            "Page.getFrameTree", "Page.createIsolatedWorld",
            # Events.
            "Overlay.inspectNodeRequested", "Overlay.nodeHighlightRequested",
            "Overlay.inspectModeCanceled", "DOM.documentUpdated",
            "Runtime.executionContextsCleared", "CSS.styleSheetAdded",
            "CSS.styleSheetRemoved", "Runtime.exceptionThrown",
            "Runtime.exceptionRevoked", "Runtime.consoleAPICalled",
            "Log.entryAdded",
        }
        self.assertLessEqual(methods, allowed, methods - allowed)
        for needed in ("CSS.getMatchedStylesForNode", "DOM.getBoxModel",
                       "Runtime.callFunctionOn"):
            self.assertIn(needed, methods)

    def test_try_goes_through_the_inspector_history(self):
        cc = self.code(self.CC.read_text())
        self.assertIn("ApplyInspectorOverrides(&GetWebContents(), changes)", cc)
        self.assertIn("UndoInspectorOverride(&GetWebContents())", cc)
        self.assertNotIn('"CSS.setStyleSheetText"', cc)
        self.assertNotIn('"CSS.createStyleSheet"', cc)
        parse = cc[cc.index("std::optional<TryRule> ParseTryRule("):]
        parse = parse[:parse.index("\n}\n")]
        for check in ("inspector::IsSafeSelector(rule.selector)",
                      "inspector::IsSafeProperty(property)",
                      "inspector::IsSafeValue(value)"):
            self.assertIn(check, parse)
        # Only selectors from the facts are applied, never placeholders.
        self.assertIn("result_->selectors.contains(rule->selector)", cc)
        inspector = self.code(
            (RAMOSUS / "ramosus_studio_inspector.cc").read_text())
        apply = inspector[inspector.index("bool ApplyInspectorOverrides("):]
        apply = apply[:apply.index("\n}\n")]
        self.assertIn("StudioEnabled()", apply)
        self.assertIn("SetOverrides(changes)", apply)
        overrides = inspector[inspector.index("bool SetOverrides("):]
        overrides = overrides[:overrides.index("\n  }\n")]
        self.assertIn("inspector::kMaxOverrides", overrides)
        self.assertIn("ApplySheet()", overrides)

    def test_script_only_in_isolated_world_and_read_only(self):
        cc = self.code(self.CC.read_text())
        self.assertIn('.Set("grantUniveralAccess", false)', cc)
        self.assertNotIn('"grantUniveralAccess", true', cc)
        resolve = cc[cc.index('"DOM.resolveNode"'):][:300]
        self.assertIn('"executionContextId"', resolve)
        js = cc[cc.index('kFacts[] = R"JS('):cc.index(')JS";')]
        for banned in ("setAttribute(", "removeAttribute", ".style.",
                       "innerHTML", "appendChild", "fetch(", "XMLHttpRequest",
                       "localStorage", "document.cookie", "eval(", ".click(",
                       "dispatchEvent"):
            self.assertNotIn(banned, js, banned)
        self.assertIn("elementFromPoint", js)
        self.assertIn("ancestors.length < 25", js)

    def test_highlight_is_ramosus_drawn(self):
        cc = self.code(self.CC.read_text())
        mode = cc[cc.index("void SendInspectMode(bool on) {"):][:700]
        for key in ("showInfo", "showRulers", "showExtensionLines"):
            self.assertIn('config.Set("%s", false)' % key, mode)
        for colour in ("contentColor", "paddingColor", "marginColor"):
            self.assertNotIn(colour, cc)

    def test_three_lines_candidates_and_devtools_fallback(self):
        cc = self.code(self.CC.read_text())
        self.assertIn("why::Certainty::kCandidate", cc)
        self.assertIn('u"Possible cause"', cc)
        self.assertIn("No rule matched — open DevTools for details", cc)
        self.assertIn("chrome::ExecuteCommand(browser, IDC_DEV_TOOLS)", cc)
        self.assertIn("item.observation", cc)
        self.assertIn("item.contributing", cc)
        self.assertIn("item.try_this", cc)

    def test_entry_points_check_the_flag(self):
        cc = self.code(self.CC.read_text())
        for fn in ("void WatchConsoleErrors(",
                   "std::vector<ConsoleError> RecentConsoleErrors(",
                   "void RequestWhy("):
            body = cc[cc.index(fn):]
            body = body[:body.index("\n}\n")]
            self.assertIn("StudioEnabled()", body, fn)
        update = cc[cc.index("void Update(StudioSession* session"):][:400]
        self.assertIn("StudioEnabled()", update)
        self.assertIn("Mode::kDebug", self.code(self.CC.read_text()))

    def test_hooks_in_studio_window_and_inspector(self):
        studio = self.code((RAMOSUS / "ramosus_studio.cc").read_text())
        update = studio[studio.index("class StudioWindow"):]
        # The Why Inspector subscribes and hands over picking first.
        self.assertLess(update.index("why_->Update(session, web_view"),
                        update.index("inspector_->Update(session, web_view"))
        start = studio[studio.index("if (session->Start()) {"):][:300]
        self.assertIn("WatchConsoleErrors(session_.get())", start)
        self.assertIn("SetIssuesCallback(", studio)
        self.assertIn("why_->ToggleConsoleErrors(", studio)
        inspector = self.code(
            (RAMOSUS / "ramosus_studio_inspector.cc").read_text())
        why = inspector[inspector.index("void OnWhy() {"):]
        why = why[:why.index("\n  }\n")]
        self.assertIn("RequestWhy(", why)
        self.assertIn("Mode::kDebug", why)
        self.assertIn('"lightbulb"', inspector)

    def test_console_list_is_capped(self):
        header = self.H.read_text()
        self.assertIn("kMaxConsoleErrors = 50", header)
        self.assertIn("kMaxConsoleErrorText = 300", header)
        cc = self.code(self.CC.read_text())
        self.assertIn("entries_.size() > why::kMaxConsoleErrors", cc)



class StudioHandoffRuntimeContractTest(unittest.TestCase):
    """ST3 runtime: Send to Agent, Visual Diff, Session Memory."""

    CC = RAMOSUS / "ramosus_studio_handoff.cc"
    H = RAMOSUS / "ramosus_studio_handoff.h"

    @staticmethod
    def code(text):
        return re.sub(r"//[^\n]*", "", text)

    def function(self, code, signature):
        body = code[code.index(signature):]
        return body[:body.index("\n  }\n")]

    def test_sanitiser_runs_before_clipboard_and_files(self):
        cc = self.code(self.CC.read_text())
        # The bundle is sanitised when it is built...
        build = self.function(cc, "void OnBundleCapture(")
        self.assertIn("handoff::Sanitize(std::move(bundle))", build)
        for field in ("bundle.user_note = handoff::CleanText(",
                      "bundle.selector = handoff::CleanText(",
                      "handoff::CleanText(item.selector)"):
            self.assertIn(field, build)
        # ...and rendered only through ToMarkdown (which sanitises again)
        # before the clipboard and before the folder.
        copy = self.function(cc, "void OnTempScreenshot(")
        self.assertLess(copy.index("handoff::ToMarkdown(bundle)"),
                        copy.index("ScopedClipboardWriter"))
        write = cc[cc.index("FolderResult WriteToProjectFolder("):]
        write = write[:write.index("\n}\n")]
        self.assertIn("handoff::ToMarkdown(bundle)", write)
        self.assertEqual(cc.count("ScopedClipboardWriter("), 2)
        # Network URLs are cleaned as they arrive, never kept raw.
        self.assertIn("entry.url = handoff::CleanUrl(url);", cc)

    def test_writes_only_under_the_chosen_folder(self):
        cc = self.code(self.CC.read_text())
        write = cc[cc.index("FolderResult WriteToProjectFolder("):]
        write = write[:write.index("\n}\n")]
        self.assertIn('FILE_PATH_LITERAL(".ramosus")', write)
        self.assertIn('FILE_PATH_LITERAL("handoff")', write)
        self.assertIn("base::MakeAbsoluteFilePath(folder)", write)
        self.assertIn("root.IsParent(real)", write)
        self.assertIn("EnsurePlainDirectory(ramosus)", write)
        self.assertIn("IsSafeStem(stem)", write)
        # New files only: O_CREAT|O_EXCL, never overwrite, links refused.
        new_file = cc[cc.index("bool WriteNewFile("):]
        new_file = new_file[:new_file.index("\n}\n")]
        self.assertIn("base::File::FLAG_CREATE | base::File::FLAG_WRITE",
                      new_file)
        self.assertNotIn("FLAG_CREATE_ALWAYS", cc)
        self.assertNotIn("FLAG_OPEN_TRUNCATED", cc)
        self.assertIn("base::IsLink(dir)", cc)
        # Every file write goes through WriteNewFile; nothing else writes.
        for banned in ("base::WriteFile", "ImportantFileWriter",
                       "base::CopyFile", "base::Move(", "base::ReplaceFile",
                       "base::AppendToFile"):
            self.assertNotIn(banned, cc, banned)
        self.assertEqual(cc.count("base::File file("), 1)
        # Writes run on a blocking pool, not the UI thread.
        self.assertIn("base::MayBlock()", cc)
        self.assertEqual(cc.count("PostTaskAndReplyWithResult("), 2)
        # The folder is the user's choice (a folder dialog), per origin.
        self.assertIn("ui::SelectFileDialog::SELECT_FOLDER", cc)
        self.assertIn("SetStudioProjectFolder(p, origin,", cc)
        little = (RAMOSUS / "ramosus_little.cc").read_text()
        self.assertIn('.Set("studio_folders", std::move(folders))', little)
        sync = (RAMOSUS / "ramosus_sync_sources.cc").read_text()
        self.assertNotIn("studio_folder", sync)
        self.assertNotIn("StudioProjectFolder", sync)

    def test_no_network_mcp_or_ai(self):
        for path in (self.CC, self.H):
            code = self.code(path.read_text())
            for banned in ("net/", "network::", "URLLoader",
                           "SimpleURLLoader", "fetch(", "XMLHttpRequest",
                           "WebSocket", "mcp", "MCP", "unix_domain",
                           "UnixDomain", "socket", "remote-debugging"):
                self.assertNotIn(banned, code, f"{path.name}: {banned}")
            lowered = code.lower()
            for banned in ("llm", "openai", "anthropic", "ollama", "gemini",
                           "chatgpt"):
                self.assertNotIn(banned, lowered, f"{path.name}: {banned}")

    def test_cdp_is_read_only_and_scoped(self):
        cc = self.code(self.CC.read_text())
        methods = set(re.findall(
            r'"((?:DOM|CSS|Overlay|Page|Runtime|Input|Emulation|Network|'
            r'Fetch|Target|Browser|Storage|IO|Log|Animation|DOMSnapshot)'
            r'\.[A-Za-z]+)"', cc))
        allowed = {
            "Network.enable", "Page.enable", "Page.getFrameTree",
            "Page.createIsolatedWorld", "Runtime.callFunctionOn",
            "Page.captureScreenshot", "Animation.getPlaybackRate",
            "Animation.setPlaybackRate",
            # Events.
            "Network.requestWillBeSent", "Network.responseReceived",
            "Network.loadingFinished", "Network.loadingFailed",
            "Runtime.executionContextsCleared", "Page.loadEventFired",
            "Runtime.consoleAPICalled",
        }
        self.assertLessEqual(methods, allowed, methods - allowed)
        self.assertIn('.Set("grantUniveralAccess", false)', cc)
        call = cc[cc.index('"Runtime.callFunctionOn"'):][:400]
        self.assertIn('"executionContextId"', call)
        self.assertIn('"arguments"', call)
        js = cc[cc.index('kCollect[] = R"JS('):cc.index(')JS";')]
        for banned in ("setAttribute(", "removeAttribute", ".style.",
                       "innerHTML", "appendChild", "fetch(", "XMLHttpRequest",
                       "localStorage", "document.cookie", "eval(", ".click(",
                       "dispatchEvent", "sendBeacon", "postMessage"):
            self.assertNotIn(banned, js, banned)
        # The screenshot is a clip from the surface (untrusted client).
        shot = cc[cc.index('"Page.captureScreenshot"'):][:500]
        self.assertIn('.Set("clip"', shot)
        self.assertIn('.Set("fromSurface", true)', shot)
        # Animations are frozen only while capturing and put back, also
        # when Studio turns off mid-capture.
        self.assertIn('base::DictValue().Set("playbackRate", 0.0)', cc)
        restore = self.function(cc, "void RestoreAnimations() {")
        self.assertIn("*frozen_rate_", restore)
        shutdown = self.function(cc, "void OnWillShutdown() {")
        self.assertIn("RestoreAnimations()", shutdown)
        finish = self.function(cc, "void Finish(CaptureCallback done")
        self.assertIn("RestoreAnimations()", finish)

    def test_entry_points_check_the_flag(self):
        cc = self.code(self.CC.read_text())
        for fn in ("void WatchHandoff(", "void RequestSendToAgent("):
            body = cc[cc.index(fn):]
            body = body[:body.index("\n}\n")]
            self.assertIn("StudioEnabled()", body, fn)
        update = cc[cc.index("  void Update(StudioSession* session,"):][:400]
        self.assertIn("StudioEnabled()", update)

    def test_visual_diff_uses_core_and_triggers(self):
        cc = self.code(self.CC.read_text())
        self.assertIn("handoff::Diff(baseline_->boxes, snapshot.boxes)", cc)
        self.assertIn("handoff::SummaryText(handoff::Summarize(", cc)
        self.assertIn('"Page.loadEventFired"', cc)
        self.assertIn('"[vite] hot updated"', cc)
        self.assertIn('u"Compare"', cc)
        self.assertIn('u"Before"', cc)
        self.assertIn('u"After"', cc)

    def test_session_memory_reuses_evidence(self):
        cc = self.code(self.CC.read_text())
        keep = self.function(cc, "void OnBundleForKeep(")
        self.assertIn("KeepAsEvidence(window, web, text, page)", keep)
        self.assertIn("KeepAsEvidenceInNewActivity(window, web, text, page)",
                      keep)
        self.assertIn("workspace::CleanQuote(handoff::CleanText(quote))", keep)
        self.assertIn("WorkspaceService::IsEnabledFor(profile())", cc)

    def test_hooks_in_toolbar_tab_helper_and_popover(self):
        studio = self.code((RAMOSUS / "ramosus_studio.cc").read_text())
        self.assertNotIn("Send to Agent is not available yet", studio)
        self.assertNotIn("SetEnabled(false)", studio[
            studio.index("class SendButton"):studio.index("class IssuesButton")])
        self.assertIn("toolbar->SetSendCallback(", studio)
        self.assertIn("handoff_->ToggleSheet()", studio)
        start = studio[studio.index("if (session->Start()) {"):][:400]
        self.assertIn("WatchHandoff(session_.get())", start)
        update = studio[studio.index("class StudioWindow"):]
        self.assertLess(update.index("inspector_->Update(session, web_view"),
                        update.index("handoff_->Update(session, web_view"))
        inspector = self.code(
            (RAMOSUS / "ramosus_studio_inspector.cc").read_text())
        send = inspector[inspector.index("void OnSend() {"):]
        send = send[:send.index("\n  }\n")]
        self.assertIn("RequestSendToAgent(", send)
        self.assertIn('"share-2"', inspector)
        why = (RAMOSUS / "ramosus_studio_why.h").read_text()
        self.assertIn("std::vector<std::string> WhyDiagnosesFor(", why)



class StudioReviewFixesContractTest(unittest.TestCase):
    """Review fixes: subframes, host-closed clean-up, async tab binding."""

    @staticmethod
    def code(text):
        return re.sub(r"//[^\n]*", "", text)

    @staticmethod
    def body(code, signature, end="\n  }\n"):
        text = code[code.index(signature):]
        return text[:text.index(end)]

    def test_subframes_of_other_schemes_do_not_detach_studio(self):
        # Chromium asks the main-frame client about every subframe
        # navigation and force-detaches on false; an extension's or a custom
        # scheme's iframe must not throw Studio off a target page.
        cc = self.code((RAMOSUS / "ramosus_studio.cc").read_text())
        policy = self.body(
            cc, "bool MayAttachToURL(const GURL& url, bool is_webui) {")
        self.assertIn("if (is_webui) {", policy)
        self.assertIn("return ShouldBeOn(url);", policy)
        self.assertIn("!PrivilegedScheme(url)", policy)
        self.assertIn("ShouldBeOn(web_contents()->GetLastCommittedURL())",
                      policy)
        self.assertNotIn("SchemeIsHTTPOrHTTPS() ||", policy)
        privileged = self.body(cc, "bool PrivilegedScheme(const GURL& url) {",
                               "\n}\n")
        for scheme in ("url::kFileScheme", "url::kFileSystemScheme",
                       "content::kChromeUIScheme",
                       "content::kChromeUIUntrustedScheme",
                       "content::kChromeDevToolsScheme"):
            self.assertIn(scheme, privileged)
        self.assertNotIn("kExtensionScheme", privileged)

    def test_host_closed_session_sweeps_studio_stylesheet(self):
        cc = self.code((RAMOSUS / "ramosus_studio.cc").read_text())
        closed = self.body(cc, "void OnSessionClosed() {")
        self.assertIn("std::make_unique<StaleSheetSweeper>(", closed)
        self.assertIn("if (ShouldBeOn(url))", closed)
        sweeper = cc[cc.index("class StaleSheetSweeper {"):]
        sweeper = sweeper[:sweeper.index("\n};\n")]
        self.assertIn('*origin != "inspector"', sweeper)
        self.assertIn('"CSS.getStyleSheetText"', sweeper)
        self.assertIn("starts_with(inspector::kStyleSheetMarker)", sweeper)
        self.assertIn('"CSS.setStyleSheetText"', sweeper)
        self.assertIn('.Set("text", std::string())', sweeper)
        drop = self.body(cc, "void DropSweeper() {")
        self.assertLess(drop.index("sweeper_->Stop()"),
                        drop.index("DeleteSoon("))
        core = (RAMOSUS / "ramosus_studio_inspector_core.h").read_text()
        self.assertIn("std::string(kStyleSheetMarker)", core)

    def test_keep_and_save_follow_the_tab_they_captured(self):
        cc = self.code((RAMOSUS / "ramosus_studio_handoff.cc").read_text())
        keep = self.body(cc, "void OnBundleForKeep(")
        self.assertIn("base::WeakPtr<HandoffController> origin", keep)
        self.assertIn("origin.get() != controller_.get()", keep)
        self.assertIn("origin_key != OriginKey()", keep)
        self.assertLess(keep.index("origin.get() != controller_.get()"),
                        keep.index("KeepAsEvidence("))
        self.assertNotIn("controller_->last_saved()", keep)
        saved = self.body(cc, "void OnSaved(")
        self.assertIn("origin->set_last_saved(result.markdown)", saved)
        self.assertNotIn("controller_->set_last_saved", saved)

    def test_inspector_core_is_unit_tested(self):
        test = (RAMOSUS / "tests" / "ramosus_studio_test.cc").read_text()
        self.assertIn('#include "chrome/browser/ui/views/ramosus/'
                      'ramosus_studio_inspector_core.h"', test)
        for fn in ("InspectorRejectsInjection();", "InspectorStyleSheetText();",
                   "InspectorUndoRedo();"):
            self.assertIn(fn, test)

    def test_outer_html_attributes_are_cleaned(self):
        core = (RAMOSUS / "ramosus_studio_handoff_core.h").read_text()
        sanitize = core[core.index("inline Bundle Sanitize(Bundle in) {"):]
        self.assertIn("RedactTagSecrets(RedactPasswordInputs(", sanitize[:600])
        self.assertIn('"&amp;"', core)
        test = (RAMOSUS / "tests" / "ramosus_studio_handoff_test.cc").read_text()
        self.assertIn("TagSecrets();", test)


if __name__ == "__main__":
    unittest.main()
