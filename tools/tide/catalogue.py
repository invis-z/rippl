from tide.bookmarks import bookmarks
from tide.eq import eq
from tide.folders import folders
from tide.languages import languages
from tide.player_page import player
from tide.sync import sync
from tide.themes import themes
from tide.update import update

ACTIONS = {function.action.name: function.action
           for function in (sync, folders, bookmarks, eq, languages, themes, player, update)}
