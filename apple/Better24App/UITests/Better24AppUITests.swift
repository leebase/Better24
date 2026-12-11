import XCTest

@MainActor
final class Better24AppUITests: XCTestCase {
    override func setUpWithError() throws {
        continueAfterFailure = false
    }

    private func launchApp(extraArgs: [String] = []) -> XCUIApplication {
        let app = XCUIApplication()
        app.launchArguments = ["-UITestEphemeralStore", "-UITestDeterministicHand"] + extraArgs
        app.launch()
        #if os(macOS)
        app.activate()
        #endif
        return app
    }

    private func press(_ element: XCUIElement) {
        #if os(macOS)
        element.click()
        #else
        element.tap()
        #endif
    }

    #if os(iOS)
    private var isPad: Bool {
        UIDevice.current.userInterfaceIdiom == .pad
    }
    #endif

    private func anyElement(_ app: XCUIApplication, id: String) -> XCUIElement {
        app.descendants(matching: .any).matching(identifier: id).firstMatch
    }

    func testSoloFractionalTileMergingAndHints() throws {
        let app = launchApp()

        // Verify card & initial tiles appear
        XCTAssertTrue(anyElement(app, id: "classic_card_view").waitForExistence(timeout: 8))
        let tile0 = app.buttons["solo_tile_0"]
        let tile1 = app.buttons["solo_tile_1"]
        let tile2 = app.buttons["solo_tile_2"]
        let opDiv = app.buttons["solo_op_div"]
        let opSub = app.buttons["solo_op_sub"]
        XCTAssertTrue(tile0.waitForExistence(timeout: 5))
        XCTAssertTrue(opDiv.exists)

        // Reveal Tier 1 Hint, then solve [3, 3, 8, 8]
        let hintButton = app.buttons["solo_hint_button"]
        XCTAssertTrue(hintButton.exists)
        press(hintButton)

        // Solve [3, 3, 8, 8] -> 8 / 3 = 8/3
        press(tile2)
        press(opDiv)
        press(tile0)

        // 3 - 8/3 = 1/3
        press(tile1)
        press(opSub)
        press(tile0)

        // 8 / (1/3) = 24
        press(tile1)
        press(opDiv)
        press(tile0)

        // Verify solved count incremented (robust against auto-advance timing on both iOS label and macOS value)
        let solvedLabel = app.staticTexts["solo_session_solved_label"]
        XCTAssertTrue(solvedLabel.waitForExistence(timeout: 5))
        let predicate = NSPredicate(format: "label CONTAINS %@ OR value CONTAINS %@", "1", "1")
        let exp = XCTNSPredicateExpectation(predicate: predicate, object: solvedLabel)
        wait(for: [exp], timeout: 5.0)

        #if os(iOS)
        if !isPad {
            // Exercise iPhone Deck/Theme & Stats sheets
            let themeBtn = app.buttons["phone_theme_button"]
            XCTAssertTrue(themeBtn.waitForExistence(timeout: 3))
            press(themeBtn)
            let midnight = app.buttons["deck_option_midnight-deco"]
            XCTAssertTrue(midnight.waitForExistence(timeout: 3))
            press(midnight)
            let doneBtn = app.buttons["Done"]
            if doneBtn.exists { press(doneBtn) }

            let statsBtn = app.buttons["phone_stats_button"]
            XCTAssertTrue(statsBtn.waitForExistence(timeout: 3))
            press(statsBtn)
            let statsDone = app.buttons["Done"]
            XCTAssertTrue(statsDone.waitForExistence(timeout: 3))
            press(statsDone)
        }
        #endif
    }

    func testPadAndMacWorkspaceOrientationsAndFourSidedTabletop() throws {
        #if os(iOS)
        guard isPad else {
            throw XCTSkip("Tabletop and iPad split UI test runs on iPad")
        }
        let device = XCUIDevice.shared
        device.orientation = .landscapeLeft
        defer { device.orientation = .portrait }
        #endif

        let app = launchApp(extraArgs: ["-UITestDestination", "tabletop"])
        XCTAssertTrue(anyElement(app, id: "pad_tabletop_view").waitForExistence(timeout: 8))

        // Verify all 4 rotated claim pads exist and are hittable
        let claim0 = app.buttons["tabletop_claim_seat_0"]
        let claim1 = app.buttons["tabletop_claim_seat_1"]
        let claim2 = app.buttons["tabletop_claim_seat_2"]
        let claim3 = app.buttons["tabletop_claim_seat_3"]
        XCTAssertTrue(claim0.waitForExistence(timeout: 5))
        XCTAssertTrue(claim1.exists && claim1.isHittable)
        XCTAssertTrue(claim2.exists && claim2.isHittable)
        XCTAssertTrue(claim3.exists && claim3.isHittable)

        // Claim Left (90° rotated) seat 1, verify rotated active pad & hit targets, then forfeit
        press(claim1)
        let forfeitBtn = app.buttons["tabletop_active_forfeit"]
        XCTAssertTrue(forfeitBtn.waitForExistence(timeout: 5))
        XCTAssertTrue(forfeitBtn.isHittable)
        let activePad = anyElement(app, id: "tabletop_active_pad")
        XCTAssertTrue(activePad.exists)
        press(forfeitBtn)

        // Verify seat 1 is locked out and card re-opened to seat 0
        XCTAssertTrue(app.staticTexts["tabletop_locked_seat_1"].waitForExistence(timeout: 4))
        XCTAssertTrue(claim0.isEnabled)

        // Claim seat 0 (Bottom 0°) and solve [3, 3, 8, 8]
        press(claim0)
        let t0 = app.buttons["tabletop_active_tile_0"]
        let t1 = app.buttons["tabletop_active_tile_1"]
        let t2 = app.buttons["tabletop_active_tile_2"]
        let opDiv = app.buttons["tabletop_active_op_div"]
        let opSub = app.buttons["tabletop_active_op_sub"]
        XCTAssertTrue(t0.waitForExistence(timeout: 4))

        press(t2)
        press(opDiv)
        press(t0)

        press(t1)
        press(opSub)
        press(t0)

        press(t1)
        press(opDiv)
        press(t0)

        // Round summary appears, then test Rematch & switching back to Solo
        let nextOrRematch = app.buttons["tabletop_next_round_button"]
        XCTAssertTrue(nextOrRematch.waitForExistence(timeout: 4))

        let rematchBtn = app.buttons["tabletop_rematch_button"]
        XCTAssertTrue(rematchBtn.exists)
        press(rematchBtn)

        // Verify 2-player & 3-player seat configurations
        let setupBtn = app.buttons["tabletop_setup_button"]
        XCTAssertTrue(setupBtn.waitForExistence(timeout: 4))
        press(setupBtn)
        #if os(macOS)
        let twoP = app.radioButtons["2 Players"]
        let threeP = app.radioButtons["3 Players"]
        #else
        let twoP = app.buttons["2 Players"]
        let threeP = app.buttons["3 Players"]
        #endif
        XCTAssertTrue(twoP.waitForExistence(timeout: 4))
        press(twoP)
        let applyBtn = app.buttons["tabletop_apply_setup_button"]
        XCTAssertTrue(applyBtn.waitForExistence(timeout: 4))
        press(applyBtn)
        XCTAssertTrue(claim0.waitForExistence(timeout: 4))
        XCTAssertTrue(claim1.exists)
        XCTAssertFalse(claim2.exists)

        press(setupBtn)
        XCTAssertTrue(threeP.waitForExistence(timeout: 4))
        press(threeP)
        press(applyBtn)
        XCTAssertTrue(claim2.waitForExistence(timeout: 4))
        XCTAssertFalse(claim3.exists)

        #if os(iOS)
        // Verify iPad Portrait orientation adaptation and Landscape Split Workspace
        device.orientation = .portrait
        let exitSolo = app.buttons["tabletop_exit_solo_button"]
        XCTAssertTrue(exitSolo.waitForExistence(timeout: 4))
        press(exitSolo)
        XCTAssertTrue(anyElement(app, id: "pad_workspace_view").waitForExistence(timeout: 5))

        device.orientation = .landscapeLeft
        XCTAssertTrue(anyElement(app, id: "classic_card_view").waitForExistence(timeout: 4))
        #endif
    }

    #if os(macOS)
    func testMacOSKeyboardShortcutsAndMenuCommands() throws {
        let app = launchApp()
        let cardView = anyElement(app, id: "classic_card_view")
        XCTAssertTrue(cardView.waitForExistence(timeout: 8))
        cardView.click()

        // Test macOS menu shortcut Cmd+Shift+H (Reveal Hint) and Cmd+2 (Midnight Art Deco deck switch)
        app.typeKey("h", modifierFlags: [.command, .shift])
        XCTAssertEqual(app.state, .runningForeground)
        XCTAssertTrue(cardView.exists && cardView.isHittable)
        let hintText = app.staticTexts
            .matching(NSPredicate(format: "value BEGINSWITH 'Final step uses' OR label BEGINSWITH 'Final step uses'"))
            .firstMatch
        XCTAssertTrue(hintText.waitForExistence(timeout: 4))

        app.typeKey("2", modifierFlags: .command)
        XCTAssertTrue(app.staticTexts["Midnight Art Deco • Modern Clean"].waitForExistence(timeout: 4))

        // Solve [3, 3, 8, 8] using hardware keyboard shortcuts (3 / 1, 2 - 1, 2 / 1 in 1-based tile indices)
        app.typeKey("3", modifierFlags: [])
        app.typeKey("/", modifierFlags: [])
        app.typeKey("1", modifierFlags: [])

        app.typeKey("2", modifierFlags: [])
        app.typeKey("-", modifierFlags: [])
        app.typeKey("1", modifierFlags: [])

        app.typeKey("2", modifierFlags: [])
        app.typeKey("/", modifierFlags: [])
        app.typeKey("1", modifierFlags: [])

        let solvedLabel = app.staticTexts["solo_session_solved_label"]
        XCTAssertTrue(solvedLabel.waitForExistence(timeout: 5))
        let predicate = NSPredicate(format: "label CONTAINS %@ OR value CONTAINS %@", "1", "1")
        let exp = XCTNSPredicateExpectation(predicate: predicate, object: solvedLabel)
        wait(for: [exp], timeout: 5.0)
    }
    #endif

    func testCaptureShowcaseScreenshots() throws {
        #if os(iOS)
        if isPad {
            let device = XCUIDevice.shared
            defer { device.orientation = .portrait }

            // 1. iPad Portrait
            device.orientation = .portrait
            let appPortrait = launchApp(extraArgs: ["-UITestClassicHand", "6,9,3,2"])
            XCTAssertTrue(anyElement(appPortrait, id: "classic_card_view").waitForExistence(timeout: 8))
            attachScreenshot(name: "ipad_portrait.png", screenshot: XCUIScreen.main.screenshot())
            appPortrait.terminate()

            // 2. iPad Landscape Split
            device.orientation = .landscapeLeft
            let appLandscape = launchApp(extraArgs: ["-UITestClassicHand", "6,9,3,2"])
            XCTAssertTrue(anyElement(appLandscape, id: "classic_card_view").waitForExistence(timeout: 8))
            attachScreenshot(name: "ipad_landscape.png", screenshot: XCUIScreen.main.screenshot())
            appLandscape.terminate()

            // 3. iPad 4-Sided Rotated Tabletop
            let appTabletop = launchApp(extraArgs: [
                "-UITestDestination", "tabletop",
                "-UITestSurface", "retro_tabletop",
                "-UITestClassicHand", "6,9,3,2",
            ])
            XCTAssertTrue(anyElement(appTabletop, id: "pad_tabletop_view").waitForExistence(timeout: 8))
            attachScreenshot(name: "ipad_tabletop_4p.png", screenshot: XCUIScreen.main.screenshot())
            appTabletop.terminate()

            // 4. iPad Rotated Active Solver (Left 90° seat claimed)
            let appActive = launchApp(extraArgs: [
                "-UITestDestination", "tabletop",
                "-UITestSurface", "retro_tabletop",
                "-UITestClassicHand", "3,3,8,8",
                "-UITestClaimSeat", "1",
            ])
            XCTAssertTrue(appActive.buttons["tabletop_active_forfeit"].waitForExistence(timeout: 8))
            attachScreenshot(name: "ipad_tabletop_active_solve.png", screenshot: XCUIScreen.main.screenshot())
            appActive.terminate()

            // 5. iPad Midnight Art Deco (dark contrast check)
            let appMidnight = launchApp(extraArgs: [
                "-UITestDeck", "midnight-deco",
                "-UITestClassicHand", "6,9,3,2",
            ])
            XCTAssertTrue(anyElement(appMidnight, id: "classic_card_view").waitForExistence(timeout: 8))
            attachScreenshot(name: "ipad_midnight_deco.png", screenshot: XCUIScreen.main.screenshot())
            appMidnight.terminate()
        } else {
            let appPhone = launchApp(extraArgs: ["-UITestClassicHand", "6,9,3,2"])
            XCTAssertTrue(anyElement(appPhone, id: "classic_card_view").waitForExistence(timeout: 8))
            attachScreenshot(name: "iphone_solo.png", screenshot: XCUIScreen.main.screenshot())
            appPhone.terminate()
        }
        #else
        let appMac = launchApp(extraArgs: ["-UITestClassicHand", "6,9,3,2"])
        XCTAssertTrue(anyElement(appMac, id: "classic_card_view").waitForExistence(timeout: 8))
        attachScreenshot(name: "macos_app.png", screenshot: appMac.windows.firstMatch.screenshot())
        appMac.terminate()
        #endif
    }

    private func attachScreenshot(name: String, screenshot: XCUIScreenshot) {
        let attachment = XCTAttachment(screenshot: screenshot)
        attachment.name = name
        attachment.lifetime = .keepAlways
        add(attachment)
    }
}
