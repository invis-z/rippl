(function (root) {
  "use strict";

  const STATE = "@codemirror/state@6.7.6";
  const VIEW = "@codemirror/view@6.44.4";
  const LANGUAGE = "@codemirror/language@6.13.1";
  const DEPENDENCIES = `?deps=${[STATE, VIEW, LANGUAGE].join(",")}`;
  const MODULES = {
    state: STATE,
    view: `${VIEW}?deps=${STATE}`,
    language: `${LANGUAGE}?deps=${STATE},${VIEW}`,
    basic: `codemirror@6.0.2${DEPENDENCIES}`,
    lint: `@codemirror/lint@6.9.8${DEPENDENCIES}`,
    toml: `@codemirror/legacy-modes@6.5.5/mode/toml${DEPENDENCIES}`,
    tags: "@lezer/highlight@1.2.3",
  };
  const KEYWORDS = /^(?:const|let|if|else|repeat|from|to|true|false)$/;

  let loading = null;

  function loadModules() {
    loading ??= Promise.all(
      Object.entries(MODULES).map(async ([name, path]) => [name, await import(`https://esm.sh/${path}`)]),
    ).then(Object.fromEntries);
    return loading;
  }

  const sceneMode = {
    name: "scene",
    token(stream) {
      if (stream.eatSpace()) {
        return null;
      }
      if (stream.match(/^\/\/.*/)) {
        return "comment";
      }
      if (stream.match(/^#[0-9a-fA-F]{6}\b/)) {
        return "atom";
      }
      if (stream.match(/^(?:0x[0-9a-fA-F]+|\d+)/)) {
        return "number";
      }
      if (stream.match(/^"(?:[^"\\]|\\.)*"/)) {
        return "string";
      }
      const word = stream.match(/^[A-Za-z_]\w*/);
      if (word) {
        const called = stream.match(/^\s*\(/, false);
        return KEYWORDS.test(word[0]) ? "keyword" : called ? "variableName.function" : "variableName";
      }
      stream.next();
      return "operator";
    },
    languageData: { commentTokens: { line: "//" } },
  };

  function extensionsFor(modules, language, onChange, onCursor) {
    const { basic, view, language: lang, toml, tags, state } = modules;
    const { tags: t } = tags;
    const colours = lang.HighlightStyle.define([
      { tag: t.comment, color: "var(--code-comment)", fontStyle: "italic" },
      { tag: t.keyword, color: "var(--code-keyword)" },
      { tag: [t.number, t.atom, t.bool], color: "var(--code-number)" },
      { tag: t.string, color: "var(--code-string)" },
      { tag: [t.function(t.variableName), t.propertyName], color: "var(--code-call)" },
      { tag: t.operator, color: "var(--code-operator)" },
    ]);
    return [
      basic.basicSetup,
      lang.StreamLanguage.define(language === "toml" ? toml.toml : sceneMode),
      lang.syntaxHighlighting(colours),
      view.EditorView.theme({}, { dark: false }),
      state.EditorState.tabSize.of(4),
      lang.indentUnit.of("    "),
      view.EditorView.updateListener.of((update) => {
        if (update.docChanged) {
          onChange(update.state.doc.toString());
        } else if (update.selectionSet && update.view.hasFocus) {
          onCursor(update.state.selection.main.head);
        }
      }),
    ];
  }

  function smallestChange(before, after) {
    let start = 0;
    const most = Math.min(before.length, after.length);
    while (start < most && before[start] === after[start]) {
      start++;
    }
    let end = 0;
    while (end < most - start && before[before.length - 1 - end] === after[after.length - 1 - end]) {
      end++;
    }
    return { from: start, to: before.length - end, insert: after.slice(start, after.length - end) };
  }

  const CodeEditor = {
    props: {
      modelValue: { type: String, required: true },
      language: { type: String, default: "toml" },
      error: { type: Object, default: null },
      reveal: { type: Object, default: null },
    },
    emits: ["update:modelValue", "cursor"],
    setup(props, { emit }) {
      const host = Vue.ref(null);
      const failed = Vue.ref(false);
      const view = Vue.shallowRef(null);
      let modules = null;

      function mark() {
        if (!view.value) {
          return;
        }
        const { doc } = view.value.state;
        const line = props.error?.line;
        const at = line && line <= doc.lines ? doc.line(line) : null;
        const found = at
          ? [{ from: at.from, to: at.to, severity: "error", message: props.error.text }]
          : [];
        view.value.dispatch(modules.lint.setDiagnostics(view.value.state, found));
      }

      function follow() {
        if (view.value && props.reveal) {
          const { start, end } = props.reveal;
          const most = view.value.state.doc.length;
          view.value.dispatch({
            selection: { anchor: Math.min(end, most), head: Math.min(start, most) },
            scrollIntoView: true,
          });
        }
      }

      Vue.onMounted(async () => {
        try {
          modules = await loadModules();
        } catch {
          failed.value = true;
          return;
        }
        if (!host.value) {
          return;
        }
        const extensions = extensionsFor(
          modules,
          props.language,
          (text) => text !== props.modelValue && emit("update:modelValue", text),
          (place) => emit("cursor", place),
        );
        view.value = Vue.markRaw(
          new modules.view.EditorView({ doc: props.modelValue, extensions, parent: host.value }),
        );
        mark();
        follow();
      });

      Vue.onBeforeUnmount(() => view.value?.destroy());

      Vue.watch(
        () => props.modelValue,
        (text) => {
          const shown = view.value?.state.doc.toString();
          if (shown !== undefined && shown !== text) {
            view.value.dispatch({ changes: smallestChange(shown, text) });
          }
        },
      );
      Vue.watch(() => props.error, mark);
      Vue.watch(() => props.reveal, follow, { flush: "post" });
      return { host, failed };
    },
    template: `
      <textarea v-if="failed" class="plain-code" spellcheck="false" :value="modelValue"
        @input="$emit('update:modelValue', $event.target.value)"></textarea>
      <div v-else ref="host" class="code"></div>
    `,
  };

  root.RipplCodeEditor = CodeEditor;
})(globalThis);
