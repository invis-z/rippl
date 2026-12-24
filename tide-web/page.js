(function (root) {
  "use strict";

  const { pages } = root.RipplPage;

  const Page = {
    setup() {
      const look = Vuetify.useTheme();
      const wanted = () => pages.find(({ key }) => `#${key}` === location.hash) ?? pages[0];
      const page = Vue.shallowRef(wanted());
      window.addEventListener("hashchange", () => {
        page.value = wanted();
      });

      function switchLook() {
        look.change(look.global.current.value.dark ? "light" : "dark");
      }
      return { pages, page, switchLook };
    },
    template: `
      <v-app>
        <div class="page" @dragover.prevent @drop.prevent>
          <header class="top">
            <h1>Tide for the web</h1>
            <nav aria-label="Pages">
              <a v-for="item in pages" :key="item.key" v-ripple :href="'#' + item.key"
                :class="{ on: item === page }" :aria-current="item === page ? 'page' : null">
                <v-icon :icon="item.icon" size="20"></v-icon>{{ item.label }}</a>
            </nav>
            <span class="grow"></span>
            <v-btn icon variant="text" density="comfortable" aria-label="Light or dark"
              @click="switchLook"><v-icon icon="contrast"></v-icon></v-btn>
          </header>
          <keep-alive><component :is="page.component" :key="page.key"></component></keep-alive>
        </div>
      </v-app>
    `,
  };

  Vue.createApp(Page).use(root.RipplLook.createLook()).mount("#app");
})(globalThis);
