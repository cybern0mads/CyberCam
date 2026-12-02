#include "recovery.hpp"
#include <iostream>
using namespace cc;
static unsigned checks=0;
static void check(bool value){++checks;if(!value)throw std::runtime_error("recovery check "+std::to_string(checks));}
int main(){
    check(recovery_sizes(Mode::Photo,"3280x2464")==std::vector<std::string_view>{"3280x2464","2304x1728","1640x1232","640x480"});
    check(recovery_sizes(Mode::Photo,"2304x1728").size()==3);
    check(recovery_sizes(Mode::Video,"1920x1080").size()==7);
    check(recovery_sizes(Mode::Lapse,"1280x960").size()==4);
    check(recovery_sizes(Mode::Gif,"320x240").size()==1);
    check(memory_failure(std::system_error(ENOMEM,std::generic_category())));
    check(memory_failure(std::bad_alloc()));
    check(!memory_failure(std::system_error(EBUSY,std::generic_category())));
    check(!memory_failure(std::runtime_error("no camera detected")));
    std::vector<std::string> attempts;Settings preferred;preferred.photo="3280x2464";
    unsigned failures=0;auto fail=[&](auto,unsigned,const auto&){++failures;};
    auto actual=recover_resolution(Mode::Photo,preferred.photo,[&](auto size){attempts.emplace_back(size);if(size!="1640x1232")throw std::system_error(ENOMEM,std::generic_category());},fail);
    check(actual=="1640x1232");check(preferred.photo=="3280x2464");check(attempts==std::vector<std::string>{"3280x2464","3280x2464","2304x1728","2304x1728","1640x1232"});check(failures==4);
    attempts.clear();failures=0;actual=recover_resolution(Mode::Photo,preferred.photo,[&](auto size){attempts.emplace_back(size);if(attempts.size()==1)throw std::bad_alloc();},fail);check(actual==preferred.photo&&attempts.size()==2&&failures==1);
    attempts.clear();try{recover_resolution(Mode::Video,"1920x1080",[&](auto size){attempts.emplace_back(size);throw std::system_error(EBUSY,std::generic_category());},fail);check(false);}catch(const std::system_error &){check(attempts.size()==1);}
    attempts.clear();try{recover_resolution(Mode::Photo,preferred.photo,[&](auto size){attempts.emplace_back(size);throw std::system_error(ENOMEM,std::generic_category());},fail);check(false);}catch(const std::system_error &){check(attempts.size()==6&&attempts.back()=="640x480");}
    std::cout<<checks<<" recovery checks passed\n";
}
