(function (root) {
  "use strict";

  const { EDITOR, sections } = root.RipplPage;

  sections.push({
    key: "source",
    label: "Source",
    icon: "code",
    order: 90,
    component: {
      components: { CodeEditor: root.RipplCodeEditor },
      setup() {
        const editor = Vue.inject(EDITOR);
        const { state } = editor;
        const error = Vue.computed(() => (state.error?.source === "toml" ? state.error : null));
        return { state, error, change: (text) => editor.setText(text) };
      },
      template: `
        <div class="fill">
          <h2>Source</h2>
          <p class="hint">The theme's TOML file. Changes here and in the other sections are the same
            changes; comments and layout stay as you write them.</p>
          <code-editor class="grow" :model-value="state.text" :error="error"
            @update:model-value="change"></code-editor>
        </div>
      `,
    },
  });
})(globalThis);
