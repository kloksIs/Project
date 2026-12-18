#include "server/connect.hpp"

#include <string>
#include <exception>
#include "server/database.hpp"
#include "server/server_logic.hpp"

#ifdef _WIN32
    void openlog(const char *__ident, int __option, int __facility){
        return;
    }
    void syslog(int __pri, const char *__fmt, ...){
        return;
    }
    void closelog(){
        return;
    }
    constexpr int LOG_PID = 0, LOG_CONS = 0, LOG_DAEMON = 0, LOG_ERR = 0;
#else
    #include <syslog.h>
#endif

int main(int argc, char const *argv[]){
    if (argc < 2){
        return 1;
    }

    openlog("Server", LOG_PID | LOG_CONS, LOG_DAEMON);
    try{
        UserRepository users("main.db");
        MessageRepository msgs("main.db");

        ServerLogic logic(users, msgs);

        std::string port = argv[1];
        Server server(static_cast<int>(std::stoi(port)), [&logic](const std::string& req){
            return logic.processRequest(req);
        });

        server.Start();
        server.RequestStop();
        server.Run();
        server.Stop();
    }
    catch(const std::exception& e){
        syslog(LOG_ERR, "Fatal server error: %s", e.what());
        closelog();
        return 1;
    }
    
    
    closelog();
    return 0;
}
