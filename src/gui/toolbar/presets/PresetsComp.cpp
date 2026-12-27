#include "PresetsComp.h"
#include "gui/utils/ErrorMessageView.h"

PresetsComp::PresetsComp (PresetManager& presetMgr) : chowdsp::PresetsComp (presetMgr),
                                                      presetManager (presetMgr),
                                                      saveWindow (*this),
                                                      searchWindow (*this, presetMgr)
#if BYOD_BUILD_PRESET_SERVER
                                                      ,
                                                      loginWindow (*this),
                                                      syncWindow (*this)
#endif
{
    setNextPrevButton (Drawable::createFromImageData (BinaryData::RightArrow_svg, BinaryData::RightArrow_svgSize).get(), true);
    setNextPrevButton (Drawable::createFromImageData (BinaryData::LeftArrow_svg, BinaryData::LeftArrow_svgSize).get(), false);

    presetListUpdated();

#if BYOD_BUILD_PRESET_SERVER
    loginWindow.getViewComponent().loginChangeCallback = [&]
    { presetListUpdated(); };

    syncWindow.getViewComponent().runUpdateCallback = [&] (PresetManager::PresetUpdateList& presetUpdateList)
    { updatePresetsToUpdate (presetUpdateList); };
#endif

    saveWindow.getViewComponent().presetSaveCallback = [&] (const PresetSaveInfo& saveInfo)
    { savePreset (saveInfo); };
}

void PresetsComp::presetListUpdated()
{
    auto* menu = presetBox.getRootMenu();
    menu->clear();

    int optionID = 0;
    optionID = createPresetsMenu (optionID);
    menu->addSeparator();

    optionID = addBasicPresetOptions (menu, optionID);
    menu->addSeparator();

    optionID = addPresetShareOptions (menu, optionID);
    menu->addSeparator();

#if ! JUCE_IOS
    optionID = addCustomPresetFolderOptions (menu, optionID);
#endif

#if BYOD_BUILD_PRESET_SERVER
    addPresetServerMenuOptions (optionID);
#endif

    updatePresetBoxText();
}

#if BYOD_BUILD_PRESET_SERVER
void PresetsComp::syncServerPresetsToLocal()
{
    // user must have selected a preset path before trying to sync server presets
    if (presetManager.getUserPresetPath() == File())
    {
        chooseUserPresetFolder (
            [&]
            {
                if (presetManager.getUserPresetPath() != File())
                    syncServerPresetsToLocal();
            });
        return;
    }

    jobPool->addJob (
        [safeComp = Component::SafePointer (this)]
        {
            if (safeComp->presetManager.syncServerPresetsToLocal())
            {
                PresetsServerJobPool::callSafeOnMessageThread (safeComp,
                                                               [] (auto& c)
                                                               {
                                                                   c.syncWindow.getViewComponent().updatePresetsList (c.presetManager.getServerPresetUpdateList());
                                                                   c.syncWindow.show();
                                                               });
            }
        });
}

void PresetsComp::updatePresetsToUpdate (PresetManager::PresetUpdateList& presetUpdateList)
{
    const auto& userPresetPath = presetManager.getUserPresetPath();
    if (userPresetPath == File())
    {
        jassertfalse;
        return;
    }

    for (auto& [preset, _] : presetUpdateList)
        preset.toFile (presetManager.getPresetFile (preset));

    presetManager.loadUserPresetsFromFolder (userPresetPath);
}
#endif // BYOD_BUILD_PRESET_SERVER

int PresetsComp::createPresetsMenu (int optionID)
{
    struct VendorPresetCollection
    {
        std::map<juce::String, PopupMenu> categoryPresetMenus;
        std::vector<PopupMenu::Item> nonCategoryItems;
    };

    std::map<juce::String, VendorPresetCollection> presetMapItems;
    for (const auto& presetIDPair : manager.getPresetMap())
    {
        const auto presetID = presetIDPair.first;
        const auto& preset = presetIDPair.second;

        juce::PopupMenu::Item presetItem { preset.getName() };
        presetItem.itemID = presetID + 1;
        presetItem.action = [this, &preset]
        {
            updatePresetBoxText();
            manager.loadPreset (preset);
        };

        const auto& presetCategory = preset.getCategory();
        if (presetCategory.isEmpty()) // || presetCategory == "None")
            presetMapItems[preset.getVendor()].nonCategoryItems.push_back (presetItem);
        else
            presetMapItems[preset.getVendor()].categoryPresetMenus[presetCategory].addItem (presetItem);

        optionID = juce::jmax (optionID, presetItem.itemID);
    }

    std::optional<juce::PopupMenu> userPresetsMenu {};
    for (auto& [vendorName, vendorCollection] : presetMapItems)
    {
        PopupMenu vendorMenu;
        for (auto& [category, categoryMenu] : vendorCollection.categoryPresetMenus)
            vendorMenu.addSubMenu (category, categoryMenu);

        for (auto& extraItem : vendorCollection.nonCategoryItems)
            vendorMenu.addItem (extraItem);

        if (vendorName == "User")
        {
            userPresetsMenu = vendorMenu;
            continue;
        }
        presetBox.getRootMenu()->addSubMenu (vendorName, vendorMenu);
    }

    // the user presets always go last
    if (userPresetsMenu.has_value())
        presetBox.getRootMenu()->addSubMenu ("User", *userPresetsMenu);

    return optionID;
}

int PresetsComp::addBasicPresetOptions (PopupMenu* menu, int optionID)
{
    optionID = addPresetMenuItem (menu,
                                  optionID,
                                  "Reset",
                                  [&]
                                  {
                                      if (auto* currentPreset = manager.getCurrentPreset())
                                          manager.loadPreset (*currentPreset);
                                  });

    optionID = addPresetMenuItem (menu,
                                  optionID,
                                  "Save Preset As",
                                  [&]
                                  {
                                      saveWindow.getViewComponent().prepareToShow();
                                      saveWindow.show();
                                  });

    // editing should only be allowed for user presets!
    if (presetManager.getCurrentPreset()->getVendor() == presetManager.getUserPresetName())
    {
        optionID = addPresetMenuItem (menu,
                                      optionID,
                                      "Resave Preset",
                                      [&]
                                      {
                                          if (auto* currentPreset = manager.getCurrentPreset())
                                          {
                                              auto presetFile = currentPreset->getPresetFile();
                                              if (presetFile == File())
                                                  presetFile = presetManager.getPresetFile (*currentPreset);

                                              saveWindow.getViewComponent().prepareToShow (currentPreset, presetFile);
                                              saveWindow.show();
                                          }
                                      });
    }

    // a preset from a state doesn't always know its file
    const auto findPresetFile = [this] (const chowdsp::Preset& preset)
    {
        auto presetFile = preset.getPresetFile();
        if (presetFile == File() && preset.getVendor() == presetManager.getUserPresetName())
            presetFile = presetManager.getPresetFile (preset);
        return presetFile;
    };

    if (findPresetFile (*presetManager.getCurrentPreset()).existsAsFile())
    {
        optionID = addPresetMenuItem (menu,
                                      optionID,
                                      "Delete Preset",
                                      [&, findPresetFile, safeParent = SafePointer { getParentComponent() }]
                                      {
                                          if (auto* currentPreset = manager.getCurrentPreset())
                                          {
                                              auto presetFile = findPresetFile (*currentPreset);
                                              if (! (presetFile.existsAsFile() && presetFile.hasFileExtension (PresetConstants::presetExt)))
                                              {
                                                  ErrorMessageView::showErrorMessage ("Preset Deletion Error!", "Unable to find preset file!", "OK", safeParent.getComponent());
                                                  return;
                                              }

                                              ErrorMessageView::showYesNoBox ("Preset Deletion",
                                                                              "Are you sure you want to delete this preset? This operation cannot be undone.",
                                                                              safeParent.getComponent(),
                                                                              [safeThis = SafePointer { this }, presetFile]
                                                                              {
                                                                                  if (safeThis == nullptr)
                                                                                      return;
                                                                                  auto& mgr = safeThis->presetManager;
                                                                                  presetFile.deleteFile();
                                                                                  mgr.loadDefaultPreset();
                                                                                  mgr.loadUserPresetsFromFolder (mgr.getUserPresetPath());
                                                                              });
                                          }
                                      });
    }

    return addPresetMenuItem (menu,
                              optionID,
                              "Search",
                              [this]
                              {
                                  searchWindow.getViewComponent().updatePresetSearchDatabase();
                                  searchWindow.show();
                              });
}

int PresetsComp::addPresetShareOptions (PopupMenu* menu, int optionID)
{
    optionID = addPresetMenuItem (menu,
                                  optionID,
                                  "Copy Current Preset",
                                  [&]
                                  {
                                      if (auto* currentPreset = manager.getCurrentPreset())
                                          SystemClipboard::copyTextToClipboard (currentPreset->toXml()->toString());
                                  });

    optionID = addPresetMenuItem (menu,
                                  optionID,
                                  "Paste Preset",
                                  [&]
                                  {
                                      const auto presetText = SystemClipboard::getTextFromClipboard();
#if JUCE_WASM
                                      // A page only gets what the user pastes with the keyboard
                                      if (XmlDocument::parse (presetText) == nullptr)
                                          ErrorMessageView::showErrorMessage ("Paste Preset", "Press Ctrl+V (Cmd+V on a Mac) with a preset in the clipboard, then choose \"Paste Preset\" again.", "OK", getParentComponent());
#endif
                                      if (presetText.isEmpty())
                                          return;

                                      if (auto presetXml = XmlDocument::parse (presetText))
                                          presetManager.loadPresetSafe (std::make_unique<chowdsp::Preset> (presetXml.get()),
                                                                        getParentComponent());
                                  });

#if ! JUCE_IOS
    return addPresetMenuItem (menu, optionID, "Load Preset From File", [&]
                              { loadFromFileBrowser(); });
#else
    return optionID;
#endif
}

int PresetsComp::addCustomPresetFolderOptions (PopupMenu* menu, int optionID)
{
#if JUCE_WASM
    return addPresetMenuItem (menu, optionID, "Save Current Preset To File", [&]
                              { saveToFileBrowser(); });
#endif

    if (manager.getUserPresetPath().isDirectory())
    {
        optionID = addPresetMenuItem (menu, optionID, "Go to Preset Folder...", [&]
                                      { manager.getUserPresetPath().startAsProcess(); });
    }

    return addPresetMenuItem (menu, optionID, "Choose Preset Folder...", [&]
                              { chooseUserPresetFolder ({}); });
}

#if JUCE_WASM
void PresetsComp::saveToFileBrowser()
{
    const auto* currentPreset = manager.getCurrentPreset();
    if (currentPreset == nullptr)
        return;

    // what is on the board, not what the preset was before it was changed
    const auto xml = std::shared_ptr<XmlElement> (chowdsp::Preset { currentPreset->getName(),
                                                                    currentPreset->getVendor(),
                                                                    *presetManager.savePresetState(),
                                                                    currentPreset->getCategory() }
                                                      .toXml());
    const auto name = File::createLegalFileName (currentPreset->getName()).trimCharactersAtStart ("~. ");
    fileChooser = std::make_shared<FileChooser> ("Save Preset", File ("/" + (name.isEmpty() ? String ("Untitled") : name) + PresetConstants::presetExt), "*" + PresetConstants::presetExt);
    fileChooser->launchAsync (FileBrowserComponent::saveMode, [xml] (const FileChooser& fc)
                              {
                                  if (fc.getResult() != File())
                                      xml->writeTo (fc.getResult()); });
}
#endif

void PresetsComp::loadFromFileBrowser()
{
    constexpr auto flags = FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles;
    fileChooser = std::make_shared<FileChooser> ("Load Preset", manager.getUserPresetPath(), "*" + PresetConstants::presetExt, true, false, getTopLevelComponent());
    fileChooser->launchAsync (flags,
                              [&, safeParent = SafePointer { getParentComponent() }] (const FileChooser& fc)
                              {
                                  if (fc.getResults().isEmpty())
                                      return;

#if JUCE_WASM // the file is gone afterwards, and none of the user's presets
                                  const auto presetXml = XmlDocument::parse (fc.getResult());
                                  presetManager.loadPresetSafe (std::make_unique<chowdsp::Preset> (presetXml.get()),
                                                                safeParent.getComponent());
#else
                                  presetManager.loadPresetSafe (std::make_unique<chowdsp::Preset> (fc.getResult()),
                                                                safeParent.getComponent());
#endif
                              });
}

#if BYOD_BUILD_PRESET_SERVER
int PresetsComp::addPresetServerMenuOptions (int optionID)
{
    auto menu = presetBox.getRootMenu();
    menu->addSeparator();

    if (userManager->getIsLoggedIn())
    {
        menu->addSectionHeader ("Logged in as: " + userManager->getUsername());

        PopupMenu::Item syncLocalToServerItem { "Sync Local -> Server" };
        syncLocalToServerItem.itemID = ++optionID;
        syncLocalToServerItem.action = [=]
        {
            updatePresetBoxText();
            presetManager.syncLocalPresetsToServer();
        };
        menu->addItem (syncLocalToServerItem);

        PopupMenu::Item syncServerToLocalItem { "Sync Server -> Local" };
        syncServerToLocalItem.itemID = ++optionID;
        syncServerToLocalItem.action = [=]
        {
            updatePresetBoxText();
            syncServerPresetsToLocal();
        };
        menu->addItem (syncServerToLocalItem);

        PopupMenu::Item loginItem { "Log Out" };
        loginItem.itemID = ++optionID;
        loginItem.action = [=]
        {
            updatePresetBoxText();
            userManager->logOut();
            presetListUpdated();
        };
        menu->addItem (loginItem);
    }
    else
    {
        PopupMenu::Item loginItem { "Login" };
        loginItem.itemID = ++optionID;
        loginItem.action = [=]
        {
            updatePresetBoxText();
            loginWindow.show();
        };
        menu->addItem (loginItem);
    }

    return optionID;
}
#endif // BYOD_BUILD_PRESET_SERVER

void PresetsComp::savePreset (const PresetSaveInfo& saveInfo)
{
    auto savePresetLambda = [safeParent = SafePointer { getParentComponent() }] (PresetManager& presetMgr, const PresetSaveInfo& sInfo)
    {
        auto save = [&presetMgr, sInfo]
        {
            if (sInfo.fileToReplace != File())
                sInfo.fileToReplace.deleteFile();
            presetMgr.saveUserPreset (sInfo.name, sInfo.category, sInfo.isPublic, sInfo.presetID);
        };

        const auto presetFile = presetMgr.getPresetFile (presetMgr.getUserPresetName(), sInfo.category, sInfo.name);
        if (presetFile.existsAsFile() && presetFile != sInfo.fileToReplace)
        {
            const String warningBoxTitle = "Preset Save Warning!";
            const String warningBoxMessage = "You are about to overwrite an existing preset! Are you sure you want to continue?";
            ErrorMessageView::showYesNoBox (warningBoxTitle, warningBoxMessage, safeParent.getComponent(), std::move (save));
            return;
        }

        save();
    };

    auto presetPath = manager.getUserPresetPath();
#if JUCE_WASM
    presetPath.createDirectory();
#endif
    if (presetPath == juce::File() || ! presetPath.isDirectory())
    {
        presetPath.deleteRecursively();
        chooseUserPresetFolder ([&, saveInfo = saveInfo]
                                { savePresetLambda (presetManager, saveInfo); });
    }
    else
    {
        savePresetLambda (presetManager, saveInfo);
    }
}

void PresetsComp::selectedPresetChanged()
{
    const juce::MessageManagerLock mml;
    presetListUpdated();
}
