#include "HomeActivity.h"

#include <Bitmap.h>
#include <BoardConfig.h>
#include <Epub.h>
#include <FsHelpers.h>
#include <GfxRenderer.h>
#include <HalDisplay.h>
#include <HalStorage.h>
#include <I18n.h>
#include <LibraryBuilder.h>
#include <LibraryIndexFile.h>
#include <Memory.h>
#include <Txt.h>
#include <Utf8.h>
#include <Xtc.h>

#include <algorithm>
#include <cstring>
#include <memory>
#include <vector>

#include "CrossPointSettings.h"
#include "CrossPointState.h"
#include "HapticFeedback.h"
#include "MappedInputManager.h"
#include "OpdsServerStore.h"
#include "RecentBooksStore.h"
#include "activities/apps/AppCatalog.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "util/BookProgress.h"

int HomeActivity::getMenuItemCount() const {
  int count = 5;  // File Browser, Library, File transfer, Settings, Apps
  if (!recentBooks.empty()) {
    count += recentBooks.size();
  }
  if (slotItem() != HomeMenuItem::NONE) {
    count++;
  }
  return count;
}

void HomeActivity::loadRecentBooks(int maxBooks) {
  recentBooks.clear();
  const auto& books = RECENT_BOOKS.getBooks();
  recentBooks.reserve(coverGridUi ? maxBooks : std::min(static_cast<int>(books.size()), maxBooks));

  for (const RecentBook& book : books) {
    // Limit to maximum number of recent books
    if (recentBooks.size() >= maxBooks) {
      break;
    }

    // Skip if file no longer exists
    if (RecentBooksStore::isMissing(book)) {
      continue;
    }

    recentBooks.push_back(book);
  }
}

void HomeActivity::fillCoverGridFromLibrary() {
  if (recentBooks.size() >= CoverGridHomeUi::MAX_BOOKS) return;
  // Keep the index and record together off the task stack; reuse for every row.
  struct LibraryReader {
    library::LibraryIndexFile index;
    library::ClixRecord record;
  };
  auto reader = makeUniqueNoThrow<LibraryReader>();
  if (!reader) {
    LOG_ERR("HOME", "OOM: library index");
    return;
  }
  auto& index = reader->index;
  auto& record = reader->record;
  if (!index.open(library::libraryIndexPath())) {
    index.close();
    GUI.drawPopup(renderer, tr(STR_LIBRARY_REBUILDING));
    library::BuildStats stats;
    if (!library::buildLibraryIndex("/", stats, SETTINGS.libraryUseMetadata != 0) ||
        !index.open(library::libraryIndexPath())) {
      LOG_ERR("HOME", "Cannot populate cover grid from library");
      return;
    }
  }
  for (uint16_t row = 0; row < index.bookCount() && recentBooks.size() < CoverGridHomeUi::MAX_BOOKS; ++row) {
    RecentBook book;
    if (!index.readRecord(index.ordinalForRow(library::SortOrder::RecentDesc, row), record) ||
        !index.readPath(record, book.path))
      continue;
    if (std::any_of(recentBooks.begin(), recentBooks.end(),
                    [&](const RecentBook& existing) { return existing.path == book.path; }) ||
        RecentBooksStore::isMissing(book))
      continue;
    if (!index.readTitle(record, book.title) && !index.readName(record, book.title)) continue;
    index.readAuthor(record, book.author);
    if (index.ioFailed()) break;
    recentBooks.push_back(std::move(book));
  }
}

// Books whose cover could not be made this boot; not tried again on every
// return to Home.
static std::vector<std::string> gridCoverFailures;

static bool gridCoverFailed(const std::string& path) {
  return std::find(gridCoverFailures.begin(), gridCoverFailures.end(), path) != gridCoverFailures.end();
}

void HomeActivity::resolveGridCoverPaths() {
  for (auto& book : recentBooks) {
    if (gridCoverFailed(book.path)) {
      book.coverBmpPath.clear();
      continue;
    }
    if (!book.coverBmpPath.empty()) continue;
    // Constructors only derive cache paths; no metadata parsing or image generation.
    // Keep these large objects off the task stack and release each before the next book.
    if (FsHelpers::hasReflowableBookExtension(book.path)) {
      auto epub = makeUniqueNoThrow<Epub>(book.path, "/.crosspoint");
      if (!epub) {
        LOG_ERR("HOME", "OOM: EPUB thumbnail path");
        continue;
      }
      book.coverBmpPath = epub->getThumbBmpPath();
    } else if (FsHelpers::hasXtcExtension(book.path)) {
      auto xtc = makeUniqueNoThrow<Xtc>(book.path, "/.crosspoint");
      if (!xtc) {
        LOG_ERR("HOME", "OOM: XTC thumbnail path");
        continue;
      }
      book.coverBmpPath = xtc->getThumbBmpPath();
    }
  }
}

void HomeActivity::loadGridCover(RecentBook& book, int height, bool& showingLoading, Rect& popupRect) {
  if (gridCoverFailed(book.path)) {
    book.coverBmpPath.clear();
    return;
  }
  if (!book.coverBmpPath.empty() && Storage.exists(UITheme::getCoverThumbPath(book.coverBmpPath, height).c_str()))
    return;

  const auto showLoadingOnce = [&] {
    if (showingLoading) return;
    showingLoading = true;
    popupRect = GUI.drawPopup(renderer, tr(STR_LOADING_POPUP));
    GUI.fillPopupProgress(renderer, popupRect, 0);
  };

  // Only one parser lives at a time; EPUB/XTC objects exceed the stack budget.
  if (FsHelpers::hasReflowableBookExtension(book.path)) {
    auto epub = makeUniqueNoThrow<Epub>(book.path, "/.crosspoint");
    if (!epub) {
      LOG_ERR("HOME", "OOM: cover EPUB");
      return;
    }
    book.coverBmpPath = epub->getThumbBmpPath();
    const auto thumbPath = epub->getThumbBmpPath(height);
    if (Storage.exists(thumbPath.c_str())) return;

    const bool isTextBook = Txt::isTxtOrMd(book.path);
    const auto companionCover = isTextBook ? Txt::findCompanionCoverImage(book.path) : std::string();
    if (isTextBook && companionCover.empty()) {
      gridCoverFailures.push_back(book.path);
      book.coverBmpPath.clear();
      return;
    }

    showLoadingOnce();
    if (isTextBook) {
      epub->setupCacheDir();
      if (Txt::convertCoverImageToBmp(companionCover, thumbPath, height)) return;
    } else if (epub->generateThumbBmpFromSource(height)) {
      return;
    }
  } else if (FsHelpers::hasXtcExtension(book.path)) {
    auto xtc = makeUniqueNoThrow<Xtc>(book.path, "/.crosspoint");
    if (!xtc) {
      LOG_ERR("HOME", "OOM: cover XTC");
      return;
    }
    book.coverBmpPath = xtc->getThumbBmpPath();
    if (Storage.exists(xtc->getThumbBmpPath(height).c_str())) return;
    if (xtc->load()) {
      showLoadingOnce();
      if (xtc->generateThumbBmp(height)) return;
    }
  }
  gridCoverFailures.push_back(book.path);
  book.coverBmpPath.clear();
}

bool HomeActivity::loadRecentCovers(int coverHeight) {
  recentsLoading = true;
  bool gridChanged = false;
  bool showingLoading = false;
  Rect popupRect;

  int progress = 0;
  for (RecentBook& book : recentBooks) {
    // The cover grid shares one slot size; generating at any other height
    // would rescale the dithered thumb at draw time and alias badly.
    const int thumbHeight = coverGridUi ? coverGridUi->thumbHeightFor() : coverHeight;
    if (coverGridUi) {
      const bool hadPath = !book.coverBmpPath.empty();
      loadGridCover(book, thumbHeight, showingLoading, popupRect);
      gridChanged = gridChanged || showingLoading || hadPath != !book.coverBmpPath.empty();
      ++progress;
      if (showingLoading) GUI.fillPopupProgress(renderer, popupRect, progress * 100 / recentBooks.size());
      continue;
    }
    if (!book.coverBmpPath.empty()) {
      std::string coverPath = UITheme::getCoverThumbPath(book.coverBmpPath, thumbHeight);
      if (!Storage.exists(coverPath.c_str())) {
        // If epub/txt/md, try to load the metadata for title/author and cover
        if (FsHelpers::hasReflowableBookExtension(book.path)) {
          Epub epub(book.path, "/.crosspoint");
          // Skip loading css since we only need metadata here
          const bool cacheLoaded = epub.load(false, true);

          // Try to generate thumbnail image for Continue Reading card
          if (!showingLoading) {
            showingLoading = true;
            popupRect = GUI.drawPopup(renderer, tr(STR_LOADING_POPUP));
          }
          GUI.fillPopupProgress(renderer, popupRect, 10 + progress * (90 / recentBooks.size()));
          // Without a book cache (e.g. after "Delete Book Cache") there is no cached metadata,
          // so read the cover location straight from the EPUB.
          bool success =
              cacheLoaded ? epub.generateThumbBmp(thumbHeight) : epub.generateThumbBmpFromSource(thumbHeight);
          // A cache moved from older firmware leaves the stored path stale.
          book.coverBmpPath = success ? epub.getThumbBmpPath() : "";
          RECENT_BOOKS.updateBook(book.path, book.title, book.author, book.coverBmpPath);
          coverRendered = false;
          requestUpdate();
        } else if (FsHelpers::hasXtcExtension(book.path)) {
          // Handle XTC file
          Xtc xtc(book.path, "/.crosspoint");
          if (xtc.load()) {
            // Try to generate thumbnail image for Continue Reading card
            if (!showingLoading) {
              showingLoading = true;
              popupRect = GUI.drawPopup(renderer, tr(STR_LOADING_POPUP));
            }
            GUI.fillPopupProgress(renderer, popupRect, 10 + progress * (90 / recentBooks.size()));
            bool success = xtc.generateThumbBmp(thumbHeight);
            if (!success) {
              RECENT_BOOKS.updateBook(book.path, book.title, book.author, "");
              book.coverBmpPath = "";
            }
            coverRendered = false;
            requestUpdate();
          }
        }
      }
    }
    progress++;
  }

  recentsLoaded = true;
  recentsLoading = false;
  return gridChanged;
}

void HomeActivity::onEnter() {
  Activity::onEnter();

  if (UITheme::hasPdaHome()) {
    enterPdaHome();
    return;
  }

  hasOpdsServers = OPDS_STORE.hasServers();
  // Plugin System is the global opt-in. Once enabled, expose the Plugins entry
  // even when no SD plugins are installed yet so Plugin Hub can be installed
  // from inside the Plugins screen (or users can sideload plugins manually).
  hasPlugins = SETTINGS.pluginsEnabled != 0;

  const auto& metrics = UITheme::getInstance().getMetrics();
  if (UITheme::getInstance().hasCoverGridHome()) {
    // Screen-lifetime interaction tables and component properties exceed the stack budget.
    coverGridUi = makeUniqueNoThrow<CoverGridHomeUi>(renderer);
    if (!coverGridUi) LOG_ERR("HOME", "OOM: cover grid UI; using standard home");
  }
  loadRecentBooks(coverGridUi ? CoverGridHomeUi::MAX_BOOKS : metrics.homeRecentBooksCount);
  hasContinueReading = !recentBooks.empty();
  if (coverGridUi) {
    fillCoverGridFromLibrary();
    resolveGridCoverPaths();
    const HomeMenuItem slot = slotItem();
    coverGridUi->begin(recentBooks,
                       slot == HomeMenuItem::PLUGINS        ? CoverGridHomeUi::SlotTab::PLUGINS
                       : slot == HomeMenuItem::OPDS_BROWSER ? CoverGridHomeUi::SlotTab::OPDS
                                                            : CoverGridHomeUi::SlotTab::NONE,
                       hasContinueReading);
  } else if (hasContinueReading &&
             (SETTINGS.uiTheme == CrossPointSettings::LYRA || SETTINGS.uiTheme == CrossPointSettings::COVER_GRID)) {
    continueReadingProgress = loadBookProgress(recentBooks.front().path);
  }

  const auto base = static_cast<int>(recentBooks.size());
  selectorIndex = initialMenuItem == HomeMenuItem::NONE ? 0 : base + menuItemToIndex(initialMenuItem, slotItem());

  // Trigger first update
  requestUpdate();
}

void HomeActivity::onExit() {
  Activity::onExit();

  coverGridUi.reset();

  // Free the stored cover buffer if any
  freeCoverBuffer();
}

bool HomeActivity::storeCoverBuffer() {
  // render() must have already set the cover rect; without it we'd be back to
  // cloning the whole framebuffer.
  if (coverRectW <= 0 || coverRectH <= 0) return false;
  freeCoverBuffer();
  const size_t needed = renderer.getRegionByteSize(coverRectX, coverRectY, coverRectW, coverRectH);
  if (needed == 0) return false;
  coverBuffer = static_cast<uint8_t*>(malloc(needed));
  if (!coverBuffer) {
    LOG_ERR("HOME", "OOM: cover buffer (%u bytes)", (unsigned)needed);
    return false;
  }
  coverBufferSize = needed;
  coverBufferInverted = display.isInverted();
  if (!renderer.copyRegionToBuffer(coverRectX, coverRectY, coverRectW, coverRectH, coverBuffer, coverBufferSize)) {
    free(coverBuffer);
    coverBuffer = nullptr;
    coverBufferSize = 0;
    return false;
  }
  return true;
}

bool HomeActivity::restoreCoverBuffer() {
  if (!coverBuffer || coverRectW <= 0 || coverRectH <= 0) return false;
  return renderer.copyBufferToRegion(coverRectX, coverRectY, coverRectW, coverRectH, coverBuffer, coverBufferSize);
}

void HomeActivity::freeCoverBuffer() {
  if (coverBuffer) {
    free(coverBuffer);
    coverBuffer = nullptr;
  }
  coverBufferSize = 0;
  coverBufferStored = false;
}

void HomeActivity::loop() {
  if (pdaHome) {
    loopPdaHome();
    return;
  }
  const int menuCount = getMenuItemCount();
  const auto& metrics = UITheme::getInstance().getMetrics();

  auto activateSelection = [this] {
    if (selectorIndex < recentBooks.size()) {
      onRecentBookSelected(recentBooks[selectorIndex].path);
      return;
    }
    const int menuIndex = selectorIndex - static_cast<int>(recentBooks.size());
    switch (indexToMenuItem(menuIndex, slotItem())) {
      case HomeMenuItem::FILE_BROWSER:
        onFileBrowserOpen();
        break;
      case HomeMenuItem::LIBRARY:
        onLibraryOpen();
        break;
      case HomeMenuItem::PLUGINS:
        onPluginsOpen();
        break;
      case HomeMenuItem::OPDS_BROWSER:
        onOpdsBrowserOpen();
        break;
      case HomeMenuItem::FILE_TRANSFER:
        onFileTransferOpen();
        break;
      case HomeMenuItem::SETTINGS_MENU:
        onSettingsOpen();
        break;
      case HomeMenuItem::APPS:
        onAppsOpen();
        break;
      default:
        break;
    }
  };

  // Cover grid home splits navigation by button group (see below); the flat
  // next/previous cycle is for the classic list home only.
  if (!coverGridUi) {
    buttonNavigator.onNext([this, menuCount] {
      selectorIndex = ButtonNavigator::nextIndex(selectorIndex, menuCount);
      requestUpdate();
    });

    buttonNavigator.onPrevious([this, menuCount] {
      selectorIndex = ButtonNavigator::previousIndex(selectorIndex, menuCount);
      requestUpdate();
    });
  }

  const auto swipe = mappedInput.wasSwipe();
  if (swipe == MappedInputManager::SwipeDir::Up) {
    selectorIndex = ButtonNavigator::nextIndex(selectorIndex, menuCount);
    requestUpdate();
    return;
  }
  if (swipe == MappedInputManager::SwipeDir::Down) {
    selectorIndex = ButtonNavigator::previousIndex(selectorIndex, menuCount);
    requestUpdate();
    return;
  }

  // Back is otherwise unused on the home menu: open the most recently read
  // book directly (recentBooks is most-recent-first and already pruned of
  // files missing from the SD card).
  if (mappedInput.wasReleased(MappedInputManager::Button::Back) && hasContinueReading && !recentBooks.empty()) {
    onRecentBookSelected(recentBooks[0].path);
    return;
  }

  if (coverGridUi) {
    const int touched = coverGridUi->selectedAction(mappedInput);
    if (touched >= 0 && touched < menuCount) {
      selectorIndex = touched;
      activateSelection();
      return;
    }
    if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
      activateSelection();
      return;
    }
    // Side page buttons walk the covers, front Left/Right walk the tabs
    // (selectorIndex is flat: books first, then the tab items). A press while
    // selection sits in the other band jumps into this band first.
    const int bookCount = static_cast<int>(recentBooks.size());
    const auto cycleBand = [this](const int base, const int count, const int dir) {
      if (count <= 0) return;
      int idx = selectorIndex - base;
      if (idx < 0 || idx >= count) {
        idx = dir > 0 ? 0 : count - 1;
      } else {
        idx = (idx + count + dir) % count;
      }
      selectorIndex = base + idx;
      requestUpdate();
    };
    buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Up},
                                         [&cycleBand, bookCount] { cycleBand(0, bookCount, -1); });
    buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Down},
                                         [&cycleBand, bookCount] { cycleBand(0, bookCount, +1); });
    buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Left}, [this, &cycleBand] {
      const int bookCount = static_cast<int>(recentBooks.size());
      cycleBand(bookCount, getMenuItemCount() - bookCount, -1);
    });
    buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Right}, [this, &cycleBand] {
      const int bookCount = static_cast<int>(recentBooks.size());
      cycleBand(bookCount, getMenuItemCount() - bookCount, +1);
    });
    return;
  }

  // Match the rendered cover grid, which lays tiles inside getContentArea()
  // (origin content.x + contentSidePadding, span content.width). Using
  // screen-relative getScreenWidth()/contentSidePadding here offset the touch
  // targets from the drawn covers by content.x on bezel-inset panels (EEGO A4).
  const Rect content = UITheme::getInstance().getContentArea(renderer);
  const int coverColumnCount = std::max(1, metrics.homeRecentBooksCount);
  const int recentCount = std::min(static_cast<int>(recentBooks.size()), coverColumnCount);
  const int coverColumnWidth = (content.width - 2 * metrics.contentSidePadding) / coverColumnCount;
  int touchedBook = -1;
  const auto coverTouch = mappedInput.colTouch(touchedBook, content.x + metrics.contentSidePadding, coverColumnWidth,
                                               recentCount, metrics.homeTopPadding,
                                               metrics.homeTopPadding + metrics.homeCoverTileHeight, coverColumnWidth);
  if (coverTouch != MappedInputManager::RowTouch::None) {
    // No touch-down highlight: repainting it cost a full panel refresh before
    // the tap's own. The tap selects and activates in one refresh.
    if (coverTouch != MappedInputManager::RowTouch::Down) {
      selectorIndex = touchedBook;
      haptic_feedback::touchAction();
      activateSelection();
    }
    return;
  }

  const int menuTop = metrics.homeTopPadding + metrics.homeCoverTileHeight + metrics.homeMenuTopOffset;
  const int renderedMenuCount =
      menuCount - (metrics.homeContinueReadingInMenu ? 0 : static_cast<int>(recentBooks.size()));
  int menuRow = -1;
  // Row height from the theme, not the metrics table: RoundedRaff draws
  // font-derived rows and the touch grid must match the visuals exactly.
  const int menuRowHeight = GUI.getMenuRowHeight(renderer);
  const auto menuTouch = mappedInput.rowTouch(menuRow, menuTop, menuRowHeight + metrics.menuSpacing, renderedMenuCount,
                                              0, INT32_MAX, menuRowHeight);
  if (menuTouch != MappedInputManager::RowTouch::None) {
    const int touchedIndex =
        metrics.homeContinueReadingInMenu ? menuRow : menuRow + static_cast<int>(recentBooks.size());
    if (menuTouch != MappedInputManager::RowTouch::Down) {  // no touch-down highlight, as above
      selectorIndex = touchedIndex;
      haptic_feedback::touchAction();
      activateSelection();
    }
    return;
  }

  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    activateSelection();
  }
}

void HomeActivity::render(RenderLock&&) {
  if (pdaHome) {
    renderPdaHome();
    return;
  }
  const auto& metrics = UITheme::getInstance().getMetrics();
  const auto pageWidth = renderer.getScreenWidth();
  const auto pageHeight = renderer.getScreenHeight();
  // Content columns clear the bezel insets on rounded panels. The header
  // self-insets in drawHeader, so only the cover/menu need it here.
  const Rect content = UITheme::getInstance().getContentArea(renderer);

  renderer.clearScreen();
  if (coverGridUi) {
    const auto drawGrid = [&] {
      renderer.clearScreen();
      coverGridUi->setSelection(selectorIndex);
      UITheme::getInstance().drawCoverGridHome(*coverGridUi);
      // Front Left/Right walk the tabs, so their hints read Left/Right; the
      // side page buttons (unhinted) walk the covers.
      const auto labels = mappedInput.mapLabels(hasContinueReading ? tr(STR_RESUME) : "", tr(STR_SELECT),
                                                tr(STR_DIR_LEFT), tr(STR_DIR_RIGHT));
      GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
    };
    drawGrid();
    // Slot heights are recorded during the draw above; a change (first layout
    // pass, orientation switch) means the paths must point at those sizes and
    // any missing thumbs must be generated. Resolve the covers before the
    // panel is touched and redraw into the framebuffer, so Home paints once
    // instead of three e-ink refreshes (placeholder, placeholder, covers).
    const bool heightChanged = coverGridUi->takeThumbHeightChanged();
    if (heightChanged) {
      coverGridUi->refreshCoverPaths();
      recentsLoaded = false;
    }
    // Redraw only when the covers changed: the draw above already used them.
    if (!recentsLoaded && !recentsLoading && (loadRecentCovers(CoverGridHomeUi::THUMB_HEIGHT) || heightChanged)) {
      coverGridUi->refreshCoverPaths();
      drawGrid();
      if (coverGridUi->takeThumbHeightChanged()) {
        coverGridUi->refreshCoverPaths();
        recentsLoaded = false;
        requestUpdate();
      }
    }
    renderer.displayBuffer(cleanInitialRefresh && !firstRenderDone ? HalDisplay::HALF_REFRESH
                                                                   : HalDisplay::FAST_REFRESH);
    firstRenderDone = true;
    return;
  }
  // A cover snapshot from the other output polarity holds the other byte form (night mode keeps images pre-inverted so
  // they stay positive): pasting it back after a theme switch showed the cover as a negative. Redraw it instead.
  if (coverBufferStored && coverBufferInverted != display.isInverted()) {
    freeCoverBuffer();
    coverRendered = false;
  }
  bool bufferRestored = coverRendered && coverBufferStored && restoreCoverBuffer();

  // Band spans topPadding..homeTopPadding: the cover tile starts at the fixed
  // homeTopPadding, so the height must shrink by topPadding or the band (and a
  // centered title, e.g. RoundedRaff's book title) sinks into the tile.
  // Home is the stack root: no back button in its header.
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, pageWidth, metrics.homeTopPadding - metrics.topPadding},
                 metrics.homeContinueReadingInMenu && !recentBooks.empty() ? recentBooks[0].title.c_str() : nullptr,
                 nullptr, false);

  // Record the tile rect so storeCoverBuffer (called from the theme) knows
  // which sub-region of the framebuffer to snapshot. ~16 KB in Portrait
  // instead of the 48 KB full framebuffer the previous bind captured.
  coverRectX = content.x;
  coverRectY = metrics.homeTopPadding;
  coverRectW = content.width;
  coverRectH = metrics.homeCoverTileHeight;

  GUI.drawRecentBookCover(renderer, Rect{content.x, metrics.homeTopPadding, content.width, metrics.homeCoverTileHeight},
                          recentBooks, selectorIndex, coverRendered, coverBufferStored, bufferRestored,
                          std::bind(&HomeActivity::storeCoverBuffer, this), continueReadingProgress);

  // Build menu items dynamically. Custom apps live behind the single Apps entry.
  std::vector<const char*> menuItems = {tr(STR_BROWSE_FILES), tr(STR_LIBRARY), tr(STR_FILE_TRANSFER),
                                        tr(STR_SETTINGS_TITLE), tr(STR_APPS)};
  std::vector<UIIcon> menuIcons = {Folder, Library, Transfer, Settings, Book};

  if (slotItem() != HomeMenuItem::NONE) {
    menuItems.insert(menuItems.begin() + 2, hasPlugins ? tr(STR_PLUGINS) : tr(STR_OPDS_BROWSER));
    menuIcons.insert(menuIcons.begin() + 2, hasPlugins ? Plugins : Book);
  }

  if (metrics.homeContinueReadingInMenu && !recentBooks.empty()) {
    // Insert Continue Reading at the top if enabled in theme
    menuItems.insert(menuItems.begin(), tr(STR_CONTINUE_READING));
    menuIcons.insert(menuIcons.begin(), Book);
  }

  GUI.drawButtonMenu(
      renderer,
      Rect{content.x, metrics.homeTopPadding + metrics.homeCoverTileHeight + metrics.homeMenuTopOffset, content.width,
           pageHeight - (metrics.headerHeight + metrics.homeTopPadding + metrics.verticalSpacing +
                         metrics.homeMenuTopOffset + metrics.buttonHintsHeight)},
      static_cast<int>(menuItems.size()),
      metrics.homeContinueReadingInMenu ? selectorIndex : selectorIndex - recentBooks.size(),
      [&menuItems](int index) { return std::string(menuItems[index]); },
      [&menuIcons](int index) { return menuIcons[index]; });

  const auto labels = mappedInput.mapLabels(recentBooks.empty() ? "" : tr(STR_RESUME), tr(STR_SELECT), tr(STR_DIR_UP),
                                            tr(STR_DIR_DOWN));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);

  renderer.displayBuffer(cleanInitialRefresh && !firstRenderDone ? HalDisplay::HALF_REFRESH : HalDisplay::FAST_REFRESH);

  firstRenderDone = true;
  if (!recentsLoaded && !recentsLoading) {
    recentsLoading = true;
    const int themeThumbHeight = GUI.homeCoverThumbHeight(renderer);
    loadRecentCovers(themeThumbHeight > 0 ? themeThumbHeight : metrics.homeCoverHeight);
  }
}

void HomeActivity::onRecentBookSelected(const std::string& path) { activityManager.goToReader(path); }

void HomeActivity::onFileBrowserOpen() { activityManager.goToFileBrowser(); }

void HomeActivity::onLibraryOpen() { activityManager.goToLibrary(); }

void HomeActivity::onSettingsOpen() { activityManager.goToSettings(); }

void HomeActivity::onFileTransferOpen() { activityManager.goToFileTransfer(); }

void HomeActivity::onOpdsBrowserOpen() { activityManager.goToBrowser(); }

void HomeActivity::onAppsOpen() { activityManager.goToApps(); }

void HomeActivity::onPluginsOpen() { activityManager.goToPlugins(); }

// ---- Fork: Modern PDA Home (composition D) --------------------------------

namespace {
constexpr MappedInputManager::Button HELD_BUTTONS[] = {
    MappedInputManager::Button::Back,  MappedInputManager::Button::Confirm, MappedInputManager::Button::Left,
    MappedInputManager::Button::Right, MappedInputManager::Button::Up,      MappedInputManager::Button::Down,
    MappedInputManager::Button::Power};
}  // namespace

void HomeActivity::enterPdaHome() {
  pdaHome = true;
  hasOpdsServers = OPDS_STORE.hasServers();
  hasPlugins = SETTINGS.pluginsEnabled != 0;
  pda.service = pda_home::serviceFor(hasPlugins, hasOpdsServers);
  pda.layout = pda_home::makeLayout(app_catalog::isAvailable, pda.service);
  pda.touch = mappedInput.hasTouch();
  pda.hints = !BaseTheme::buttonHintsHidden();

  const bool english = I18N.getLanguage() == Language::EN;
  for (int cell = 0; cell < pda_home::CELLS; ++cell) {
    const auto& content = pda.layout.cells[cell];
    const char* label = nullptr;
    switch (content.kind) {
      case pda_home::CellKind::Library:
        label = tr(STR_LIBRARY);
        break;
      case pda_home::CellKind::Files:
        label = english ? tr(STR_HOME_FILES) : tr(STR_BROWSE_FILES);
        break;
      case pda_home::CellKind::Transfer:
        label = english ? tr(STR_HOME_TRANSFER) : tr(STR_FILE_TRANSFER);
        break;
      case pda_home::CellKind::Settings:
        label = tr(STR_SETTINGS_TITLE);
        break;
      case pda_home::CellKind::More:
        label = tr(STR_MORE);
        break;
      case pda_home::CellKind::Service:
        label = pda.service == pda_home::Service::Plugins ? tr(STR_PLUGINS)
                                                          : (english ? tr(STR_HOME_OPDS) : tr(STR_OPDS_BROWSER));
        break;
      case pda_home::CellKind::App: {
        const auto* app = app_catalog::find(content.app);
        label = app ? app->label() : nullptr;
        break;
      }
      case pda_home::CellKind::Empty:
        break;
    }
    pda.labels[cell] = label;
  }

  // The same recent-book entry the standard Home loads; the card points at it.
  loadRecentBooks(1);
  hasContinueReading = !recentBooks.empty();
  continueReadingProgress = hasContinueReading ? loadBookProgress(recentBooks.front().path) : -1;
  pda.card = hasContinueReading;
  pda.progress = static_cast<int16_t>(continueReadingProgress);
  pda.title = hasContinueReading ? recentBooks.front().title.c_str() : nullptr;
  pda.author = hasContinueReading ? recentBooks.front().author.c_str() : nullptr;

  // Focus: Home's last-selected entry, however Home was re-entered; else the
  // entry Home was opened for; else the card on button boards (touch boards
  // rest with no focus).
  int focus = activityManager.homeRoute().restoreFocus(pda.layout, pda.card, pda.service);
  if (focus == pda_home::NONE) {
    int cell = -1;
    switch (initialMenuItem) {
      case HomeMenuItem::LIBRARY:
        cell = pda_home::cellForKind(pda.layout, pda_home::CellKind::Library);
        break;
      case HomeMenuItem::FILE_BROWSER:
        cell = pda_home::cellForKind(pda.layout, pda_home::CellKind::Files);
        break;
      case HomeMenuItem::FILE_TRANSFER:
        cell = pda_home::cellForKind(pda.layout, pda_home::CellKind::Transfer);
        break;
      case HomeMenuItem::SETTINGS_MENU:
        cell = pda_home::cellForKind(pda.layout, pda_home::CellKind::Settings);
        break;
      case HomeMenuItem::APPS:
        cell = pda_home::cellForKind(pda.layout, pda_home::CellKind::More);
        break;
      case HomeMenuItem::OPDS_BROWSER:
        // Only the service actually in the cell.
        if (pda.service == pda_home::Service::Opds) {
          cell = pda_home::cellForKind(pda.layout, pda_home::CellKind::Service);
        }
        break;
      case HomeMenuItem::PLUGINS:
        if (pda.service == pda_home::Service::Plugins) {
          cell = pda_home::cellForKind(pda.layout, pda_home::CellKind::Service);
        }
        break;
      case HomeMenuItem::NONE:
        break;
    }
    if (cell >= 0) focus = cell;
  }
  if (focus == pda_home::NONE && !pda.touch) focus = pda.card ? pda_home::CARD : 0;
  pda.setFocus(focus);
  pdaButtonsArmed = false;
  pdaTouchArmed = false;
  requestUpdate();
}

HomeActivity::PdaInputOwnership HomeActivity::ownPdaInput() {
  // A new screen visit (an overlay closed over Home) disarms both channels
  // until Home paints again.
  const uint32_t visit = activityManager.visit();
  if (pdaArmedVisit != visit) {
    pdaButtonsArmed = false;
    pdaTouchArmed = false;
  }
  if (!activityManager.isForegroundHomeShown()) return {false, false};
  pdaArmedVisit = visit;
  // A channel arms on a frame with nothing of its own held or pending. That
  // frame's edges belong to input that began before this visit, so a channel
  // is usable only from the frame after it arms.
  const PdaInputOwnership usable{pdaButtonsArmed, pdaTouchArmed};
  if (!pdaButtonsArmed) {
    bool busy = mappedInput.isPowerClickPending();
    for (const auto button : HELD_BUTTONS) busy = busy || mappedInput.isPressed(button);
    pdaButtonsArmed = !busy;
  }
  if (!pdaTouchArmed) {
    int x = 0;
    int y = 0;
    pdaTouchArmed = !mappedInput.isScreenTouchHeld(x, y);
  }
  return usable;
}

void HomeActivity::resumePdaBook() {
  if (!hasContinueReading) return;
  activityManager.homeRoute().rememberCard();
  onRecentBookSelected(recentBooks.front().path);
}

void HomeActivity::activatePdaFocus() {
  const int focus = pda.focus;
  if (focus == pda_home::CARD) {
    resumePdaBook();
    return;
  }
  if (!pda_home::focusable(pda.layout, focus)) return;
  const auto& cell = pda.layout.cells[focus];
  activityManager.homeRoute().rememberCell(cell, pda.service);
  switch (cell.kind) {
    case pda_home::CellKind::Library:
      onLibraryOpen();
      break;
    case pda_home::CellKind::Files:
      onFileBrowserOpen();
      break;
    case pda_home::CellKind::Transfer:
      onFileTransferOpen();
      break;
    case pda_home::CellKind::Settings:
      onSettingsOpen();
      break;
    case pda_home::CellKind::More:
      // More lists what this Home doesn't show, so it takes Home's service.
      activityManager.goToApps(AppId::None, pda.service);
      break;
    case pda_home::CellKind::Service:
      if (pda.service == pda_home::Service::Plugins) {
        onPluginsOpen();
      } else {
        onOpdsBrowserOpen();
      }
      break;
    case pda_home::CellKind::App:
      if (const auto* app = app_catalog::find(cell.app)) {
        // Opened from Home: that app's top-level Back returns here.
        activityManager.noteAppLaunchedFromHome(cell.app);
        app->launch();
      }
      break;
    case pda_home::CellKind::Empty:
      break;
  }
}

void HomeActivity::loopPdaHome() {
  const auto own = ownPdaInput();
  // The left-edge Back swipe (reported as Back) is touch input: it follows the
  // touch channel, and only the front Back button follows the buttons.
  const bool backGesture = mappedInput.wasBackGesture();

  if (own.touch) {
    int tapX = 0;
    int tapY = 0;
    if (mappedInput.wasScreenTapped(tapX, tapY)) {
      const int hit = PdaHomeUi(renderer, pda).hitTest(tapX, tapY);
      if (hit != pda_home::NONE) {
        haptic_feedback::touchAction();
        pda.setFocus(hit);
        activatePdaFocus();
      }
      return;
    }
    // Vertical swipes move a row (as the side buttons do, except on the X4 Pro).
    const auto swipe = mappedInput.wasSwipe();
    if (swipe == MappedInputManager::SwipeDir::Up || swipe == MappedInputManager::SwipeDir::Down) {
      pda.stepRow(swipe == MappedInputManager::SwipeDir::Up ? +1 : -1);
      requestUpdate();
      return;
    }
    // Back is otherwise unused on Home: it resumes the most recent book.
    if (backGesture) {
      resumePdaBook();
      return;
    }
  }
  if (!own.buttons) return;

  if (!backGesture && mappedInput.wasReleased(MappedInputManager::Button::Back) && hasContinueReading) {
    resumePdaBook();
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    if (pda.focus == pda_home::NONE) {
      pda.stepLinear(+1);
      requestUpdate();
      return;
    }
    activatePdaFocus();
    return;
  }

  // Front Left/Right step through the card and cells; side Up/Down move a row.
  // The X4 Pro has no front Left/Right, only its two side buttons, so there
  // they step through the card and every cell instead, in the same order.
  const bool sideStepsAll = BoardConfig::isX4Pro();
  buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Left}, [this] {
    pda.stepLinear(-1);
    requestUpdate();
  });
  buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Right}, [this] {
    pda.stepLinear(+1);
    requestUpdate();
  });
  buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Up}, [this, sideStepsAll] {
    if (sideStepsAll) {
      pda.stepLinear(-1);
    } else {
      pda.stepRow(-1);
    }
    requestUpdate();
  });
  buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Down}, [this, sideStepsAll] {
    if (sideStepsAll) {
      pda.stepLinear(+1);
    } else {
      pda.stepRow(+1);
    }
    requestUpdate();
  });
}

void HomeActivity::drawPdaCover(const Rect slot) {
  // Polarity changed since the snapshot (night mode): redraw from the thumb.
  if (coverBufferStored && coverBufferInverted != display.isInverted()) {
    freeCoverBuffer();
    coverRendered = false;
  }
  coverRectX = slot.x;
  coverRectY = slot.y;
  coverRectW = slot.width;
  coverRectH = slot.height;
  if (coverRendered && coverBufferStored && restoreCoverBuffer()) return;

  bool drawn = false;
  if (hasContinueReading && !recentBooks.front().coverBmpPath.empty()) {
    const std::string path = UITheme::getCoverThumbPath(recentBooks.front().coverBmpPath, slot.height);
    HalFile file;
    if (Storage.openFileForRead("HOME", path, file)) {
      Bitmap bitmap(file);
      if (bitmap.parseHeaders() == BmpReaderError::Ok) {
        drawn = BaseTheme::drawCoverThumbFill(renderer, bitmap, slot);
      }
    }
  }
  if (!drawn) BaseTheme::drawCoverPlaceholder(renderer, slot);
  // The snapshot holds the placeholder too, so focus moves don't reopen the
  // file; a newly generated thumb clears coverRendered and redraws.
  coverBufferStored = storeCoverBuffer();
  coverRendered = coverBufferStored;
}

void HomeActivity::renderPdaHome() {
  renderer.clearScreen();
  const PdaHomeUi ui(renderer, pda);
  const auto drawCover = [this](const Rect slot) { drawPdaCover(slot); };
  if (!pda.hints) {
    ui.render(drawCover, nullptr, nullptr);
  } else {
    const char* resume = hasContinueReading ? tr(STR_RESUME) : "";
    const auto labels = mappedInput.mapLabels(resume, tr(STR_SELECT), tr(STR_DIR_LEFT), tr(STR_DIR_RIGHT));
    const char* const hints[4] = {labels.btn1, labels.btn2, labels.btn3, labels.btn4};
    ui.render(drawCover, hints, hasContinueReading ? resume : nullptr);
  }
  renderer.displayBuffer(cleanInitialRefresh && !firstRenderDone ? HalDisplay::HALF_REFRESH : HalDisplay::FAST_REFRESH);
  firstRenderDone = true;

  // Make the card's thumb at the card's cover height; a new thumb redraws Home.
  if (hasContinueReading && !recentsLoaded && !recentsLoading) {
    loadRecentCovers(ui.coverRect().height);
  }
}
