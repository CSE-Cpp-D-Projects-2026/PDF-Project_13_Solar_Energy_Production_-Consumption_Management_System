// Menu.h - console user interface (reads std::cin, writes std::cout).
#pragma once

#include <string>
#include <vector>

#include "SolarSystem.h"

namespace solar {

class Menu {
public:
    // dataPath is the base file name; ".txt" and ".bin" are appended when saving/loading.
    Menu(SolarSystem& system, std::string dataPath);
    void run();

private:
    struct InputClosed {};   // thrown when std::cin reaches end of input

    // input helpers
    std::string ask(const std::string& prompt);
    double askNumber(const std::string& prompt);
    int askInt(const std::string& prompt);
    int askChoice(const std::string& prompt, int min, int max);   // re-asks until valid
    InstStatus askStatus();
    void subMenu(const std::string& title, const std::vector<std::string>& items, void (Menu::*handler)(int));

    void showMainMenu() const;
    bool dispatch(int choice);   // returns false when the user exits

    // submenu handlers
    void installations(int c);
    void equipment(int c);
    void energy(int c);
    void battery(int c);
    void billing(int c);
    void sorting(int c);
    void filtering(int c);
    void reports(int c);
    void exceptions(int c);

    void search();
    void save();
    void load();
    void runOneTest();
    bool confirmExit();

    SolarSystem& sys_;
    std::string base_;
};

}  // namespace solar
