// Methods of AngelRuntime::Impl. Registration is shared by Play/player/checker.
    struct Suspended { Entity owner; float remaining; asIScriptContext* context; std::uint64_t eligible; };
    struct Task { Entity owner; float remaining; std::string callback; unsigned id; std::uint64_t eligible; };
    struct Subscription { Entity owner; std::string event,callback; unsigned id; };
    std::vector<Suspended> suspended;
    std::vector<Task> tasks;
    std::vector<Subscription> subscriptions;
    std::map<asIScriptContext*,float> waits;
    std::deque<std::string> eventQueue;
    unsigned nextTask=0;
    std::uint64_t updateSequence=0;
    Entry& caller(bool teardown=false) {
        auto* context=asGetActiveContext();
        auto* entry=context?static_cast<Entry*>(context->GetUserData()):nullptr;
        if (!entry || !world || (!teardown && (stopping || entry->destroying || !world->alive(entry->entity)))) throw std::runtime_error("Operation requires a live script callback");
        return *entry;
    }
    asIScriptFunction* namedCallback(Entry& entry,const std::string& name) {
        if (name.empty() || name.size()>128 || name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_")!=std::string::npos) throw std::runtime_error("Invalid callback name");
        auto* function=entry.module->GetFunctionByDecl(("void "+name+"()").c_str());
        if (!function) throw std::runtime_error("Callback must be declared void "+name+"()");
        return function;
    }
    Entry* liveEntry(Entity owner) {
        auto it=entries.find((std::uint64_t(owner.generation)<<32)|owner.index);
        return it==entries.end()?nullptr:&it->second;
    }
    void cancelTasks(Entity owner) {
        for (auto it=suspended.begin();it!=suspended.end();) {
            if (it->owner==owner) { it->context->Abort(); it->context->Release(); it=suspended.erase(it); } else ++it;
        }
        tasks.erase(std::remove_if(tasks.begin(),tasks.end(),[&](const Task& t){return t.owner==owner;}),tasks.end());
        subscriptions.erase(std::remove_if(subscriptions.begin(),subscriptions.end(),[&](const Subscription& t){return t.owner==owner;}),subscriptions.end());
    }
    bool runnable(Entry* entry) { return entry && !entry->failed && !entry->destroying && world->alive(entry->entity) && !scheduled(entry->entity) && isActive(*world,entry->entity); }
    void advanceTasks(float dt) {
        dt=std::clamp(dt,0.0f,0.25f);
        auto contexts=std::move(suspended); suspended.clear();
        for (auto& task:contexts) {
            auto* entry=liveEntry(task.owner);
            if (!entry || entry->failed || scheduled(task.owner)) { task.context->Abort(); task.context->Release(); continue; }
            if (!runnable(entry) || task.eligible>updateSequence || (task.remaining-=dt)>0) suspended.push_back(task);
            else runContext(*entry,task.context);
        }
        std::vector<Task> ready;
        for (auto it=tasks.begin();it!=tasks.end();) {
            if (it->eligible>updateSequence || !runnable(liveEntry(it->owner))) { ++it; continue; }
            if ((it->remaining-=dt)<=0) { ready.push_back(*it); it=tasks.erase(it); } else ++it;
        }
        for (const auto& task:ready) if (auto* entry=liveEntry(task.owner); runnable(entry)) execute(*entry,namedCallback(*entry,task.callback));
        // Events emitted by listeners are deferred to the next frame, avoiding recursion.
        auto events=std::move(eventQueue); eventQueue.clear();
        for (const auto& event:events) {
            auto listeners=subscriptions;
            for (const auto& listener:listeners) {
                if (listener.event!=event || std::none_of(subscriptions.begin(),subscriptions.end(),[&](const Subscription& s){return s.id==listener.id;})) continue;
                if (auto* entry=liveEntry(listener.owner); runnable(entry)) execute(*entry,namedCallback(*entry,listener.callback));
            }
        }
    }
    Entity mouseHovered{};
    void mouse(Entity hovered,bool pressed,bool released) {
        auto emit=[&](Entity entity,const char* callback) { if (auto* entry=liveEntry(entity); runnable(entry)) call(*entry,callback); };
        if (hovered!=mouseHovered) { emit(mouseHovered,"void MouseExit()"); mouseHovered=hovered; emit(hovered,"void MouseEnter()"); }
        emit(hovered,"void MouseOver()");
        if (pressed) emit(hovered,"void MouseDown()");
        if (released) emit(hovered,"void MouseUp()");
        flushDestroy();
    }
    std::vector<std::pair<Entity,float>> timers;
    bool scheduled(Entity entity) const {
        for (unsigned depth=0; world && world->alive(entity) && depth<128; ++depth) {
            if (std::find(pendingDestroy.begin(),pendingDestroy.end(),entity)!=pendingDestroy.end()) return true;
            const auto* parent=world->tryGet<Parent>(entity); if (!parent) break; entity=parent->entity;
        }
        return false;
    }
    bool sceneAllowed() {
        if (!world || stopping) { fail("Scene operations require a playing world and are disabled during Stop"); return false; }
        if (++sceneCommands>128) { fail("Scene command limit reached (128 per script tick)"); return false; }
        return true;
    }
    void flushDestroy() {
        // Snapshot all pending subtrees: Destroy may enqueue additional requests.
        // Each pass is bounded; new requests wait for the next safe boundary.
        if (!world || pendingDestroy.empty()) return;
        auto roots=std::move(pendingDestroy); pendingDestroy.clear();
        std::vector<Entity> removed;
        for (auto root:roots) if (world->alive(root)) {
            auto nodes=hierarchySubtree(*world,root);
            removed.insert(removed.end(),nodes.begin(),nodes.end());
        }
        for (auto it=entries.begin();it!=entries.end();) {
            if (std::find(removed.begin(),removed.end(),it->second.entity)!=removed.end()) {
                discard(it->second); it=entries.erase(it);
            } else ++it;
        }
        for (auto root:roots) if (world->alive(root)) destroyHierarchy(*world,root);
    }
    void playbackEvents() {
        const auto& audioNames=AudioSource::eventNames;
        const auto& animationNames=Animation::eventNames;
        for (auto& pair:entries) {
            auto& entry=pair.second;
            if (!entry.started || entry.failed || !world->alive(entry.entity)) continue;
            auto emit=[&](auto current,auto& previous,const char* const* names) {
                // Consume while inactive, rather than replaying stale events on activation.
                const bool active=isActive(*world,entry.entity) && !scheduled(entry.entity);
                for (std::size_t i=0;i<current.size();++i) {
                    const unsigned count=current[i]-previous[i]; previous[i]=current[i];
                    for (unsigned n=0;active && n<std::min(count,32u);++n) {
                        call(entry,(std::string("void ")+names[i]+"()").c_str());
                        if (entry.failed || scheduled(entry.entity)) break;
                    }
                }
            };
            if (auto* a=world->tryGet<AudioSource>(entry.entity)) {
                if (entry.audioInstance!=a->eventInstance) { entry.audioInstance=a->eventInstance; entry.audioEvents=a->eventSequence; }
                else emit(a->eventSequence,entry.audioEvents,audioNames);
            } else { entry.audioEvents={}; entry.audioInstance=0; }
            if (auto* a=world->tryGet<Animation>(entry.entity)) {
                if (entry.animationInstance!=a->eventInstance) { entry.animationInstance=a->eventInstance; entry.animationEvents=a->eventSequence; }
                else emit(a->eventSequence,entry.animationEvents,animationNames);
            } else { entry.animationEvents={}; entry.animationInstance=0; }
        }
    }
    void navigationEvents() {
        for (auto& pair : entries) {
            auto& entry = pair.second;
            if (!entry.started || entry.failed || !world->alive(entry.entity)) {
                continue;
            }
            const auto* agent = world->tryGet<NavMeshAgent>(entry.entity);
            if (!agent) {
                entry.hadNavAgent = false;
                entry.navStatus.clear();
                continue;
            }
            const auto status = agent->status;
            if (!entry.hadNavAgent) {
                entry.hadNavAgent = true;
                entry.navStatus = status;
                continue;
            }
            if (entry.navStatus == status) {
                continue;
            }
            entry.navStatus = status;
            if (!runnable(&entry)) {
                continue;
            }
            call(entry, "void NavMeshAgentStatusChanged()");
            if (!runnable(&entry)) {
                continue;
            }
            const char* callback = status == "Moving"                ? "void NavMeshAgentMoving()"
                                   : status == "Arrived"             ? "void NavMeshAgentArrived()"
                                   : status == "Stopped"             ? "void NavMeshAgentStopped()"
                                   : status.rfind("Blocked", 0) == 0 ? "void NavMeshAgentBlocked()"
                                   : status.rfind("Unreachable", 0) == 0
                                       ? "void NavMeshAgentUnreachable()"
                                       : nullptr;
            if (callback) {
                call(entry, callback);
            }
        }
    }
    void contacts(const std::vector<ScriptContact>& events) {
        static const char* names[]{"CollisionEnter","CollisionStay","CollisionExit","TriggerEnter","TriggerStay","TriggerExit"};
        unsigned count=0;
        for (const auto& event:events) {
            if (++count>4096) { log("Contact callback limit reached (4096)"); break; }
            if (event.phase<0 || event.phase>2) continue;
            auto key=(std::uint64_t(event.receiver.generation)<<32)|event.receiver.index;
            auto it=entries.find(key);
            if (it==entries.end()) continue;
            auto& entry=it->second;
            if (!entry.started || entry.failed || !world->alive(event.receiver) ||
                !isActive(*world,event.receiver) || scheduled(event.receiver)) continue;
            const std::string declaration=std::string("void ")+names[event.phase+(event.trigger?3:0)]+"(GameObject@)";
            execute(entry,entry.module->GetFunctionByDecl(declaration.c_str()),0,event.other);
        }
        flushDestroy();
    }
    std::vector<RayHit> query(Vec3 origin,Vec3 direction,float distance,float radius,unsigned mask,bool triggers,Entity ignored,int mode) {
        if (!world || !services.query) throw std::runtime_error("Physics service unavailable");
        if (!valid(origin) || !valid(direction) || !std::isfinite(distance) || distance<=0 || distance>1000000 ||
            !std::isfinite(radius) || radius<0 || radius>10000) throw std::runtime_error("Invalid physics query");
        if (mode!=1) {
            const auto size=std::sqrt(dot(direction,direction));
            if (size<1e-6f) throw std::runtime_error("Ray direction must be nonzero");
            direction=direction*(1/size);
        }
        auto hits=services.query(origin,direction,distance,radius,mask,triggers,ignored,mode);
        if (hits.size()>1024) { hits.resize(1024); log("Physics result limit reached (1024)"); }
        return hits;
    }
    void bindGameplay() {
        using B=ComponentBindings;
        checked(engine->RegisterObjectType("RayHit",0,asOBJ_REF));
        checked(engine->RegisterObjectBehaviour("RayHit",asBEHAVE_ADDREF,"void f()",asFUNCTION(ScriptRayHit::addRef),asCALL_GENERIC));
        checked(engine->RegisterObjectBehaviour("RayHit",asBEHAVE_RELEASE,"void f()",asFUNCTION(ScriptRayHit::release),asCALL_GENERIC));
        components.method("RayHit","Vector3 get_point() const property",[](asIScriptGeneric* g) { B::result(g,static_cast<ScriptRayHit*>(g->GetObject())->hit.point); });
        components.method("RayHit","Vector3 get_normal() const property",[](asIScriptGeneric* g) { B::result(g,static_cast<ScriptRayHit*>(g->GetObject())->hit.normal); });
        components.method("RayHit","float get_distance() const property",[](asIScriptGeneric* g) { B::result(g,static_cast<ScriptRayHit*>(g->GetObject())->hit.distance); });
        components.method("RayHit","GameObject@ getObject() const",[](asIScriptGeneric* g) {
            auto* hit=static_cast<ScriptRayHit*>(g->GetObject());
            g->SetReturnAddress(hit->world && hit->world->alive(hit->hit.entity) ? new Object{1,hit->world,hit->hit.entity} : nullptr);
        });
        auto saveKey=[](const std::string& key) { if (key.empty() || key.size()>128 || key.find('\0')!=std::string::npos) throw std::runtime_error("Invalid save key"); };
        checked(engine->SetDefaultNamespace("SaveData"));
        components.global("string get(const string &in key, const string &in fallback = \"\")",[this,saveKey](asIScriptGeneric* g) {
            caller(true); auto key=B::read<std::string>(g); saveKey(key);
            if (!services.saveGet) throw std::runtime_error("Save service unavailable"); B::result(g,services.saveGet(key,B::read<std::string>(g,1)));
        });
        components.global("bool has(const string &in key)",[this,saveKey](asIScriptGeneric* g) {
            caller(true); auto key=B::read<std::string>(g); saveKey(key);
            if (!services.saveHas) throw std::runtime_error("Save service unavailable"); B::result(g,services.saveHas(key));
        });
        components.global("void set(const string &in key, const string &in value)",[this,saveKey](asIScriptGeneric* g) {
            caller(); auto key=B::read<std::string>(g),value=B::read<std::string>(g,1); saveKey(key);
            if (value.size()>4096) throw std::runtime_error("Save value too long");
            if (!services.saveWrite) throw std::runtime_error("Save service unavailable"); services.saveWrite(key,&value);
        });
        components.global("void remove(const string &in key)",[this,saveKey](asIScriptGeneric* g) {
            caller(true); auto key=B::read<std::string>(g); saveKey(key);
            if (!services.saveWrite) throw std::runtime_error("Save service unavailable"); services.saveWrite(key,nullptr);
        });
        checked(engine->SetDefaultNamespace("Tasks"));
        components.global("void wait(float seconds)",[this](asIScriptGeneric* g) {
            caller(); auto seconds=B::read<float>(g);
            if (!std::isfinite(seconds) || seconds<0 || seconds>86400 || suspended.size()>=128) throw std::runtime_error("Invalid wait or task limit reached");
            auto* context=asGetActiveContext(); waits[context]=seconds; context->Suspend();
        });
        components.global("uint after(float seconds, const string &in callback)",[this](asIScriptGeneric* g) {
            auto& entry=caller(); auto seconds=B::read<float>(g); auto name=B::read<std::string>(g,1); namedCallback(entry,name);
            if (!std::isfinite(seconds) || seconds<0 || seconds>86400 || tasks.size()>=128) throw std::runtime_error("Invalid delay or task limit reached");
            tasks.push_back({entry.entity,seconds,name,++nextTask,updateSequence+1}); B::result(g,nextTask);
        });
        components.global("bool cancel(uint id)",[this](asIScriptGeneric* g) {
            auto owner=caller(true).entity; auto id=B::read<unsigned>(g); auto size=tasks.size();
            tasks.erase(std::remove_if(tasks.begin(),tasks.end(),[&](const Task& t){return t.owner==owner && t.id==id;}),tasks.end()); B::result(g,tasks.size()!=size);
        });
        checked(engine->SetDefaultNamespace("Events"));
        components.global("uint subscribe(const string &in event, const string &in callback)",[this](asIScriptGeneric* g) {
            auto& entry=caller(); auto event=B::read<std::string>(g),name=B::read<std::string>(g,1); namedCallback(entry,name);
            if (event.empty() || event.size()>128 || subscriptions.size()>=256) throw std::runtime_error("Invalid event or subscription limit reached");
            subscriptions.push_back({entry.entity,event,name,++nextTask}); B::result(g,nextTask);
        });
        components.global("void unsubscribe(uint id)",[this](asIScriptGeneric* g) {
            auto owner=caller(true).entity; auto id=B::read<unsigned>(g);
            subscriptions.erase(std::remove_if(subscriptions.begin(),subscriptions.end(),[&](const Subscription& s){return s.owner==owner && s.id==id;}),subscriptions.end());
        });
        components.global("void emit(const string &in event)",[this](asIScriptGeneric* g) {
            caller(); auto event=B::read<std::string>(g);
            if (event.empty() || event.size()>128 || eventQueue.size()>=64) throw std::runtime_error("Invalid event or event queue full");
            eventQueue.push_back(event);
        });
        checked(engine->SetDefaultNamespace(""));
        components.method("GameObject","bool call(const string &in callback)",[this](asIScriptGeneric* g) {
            caller(); auto* object=static_cast<Object*>(g->GetObject());
            if (object->world!=world || !object->alive()) throw std::runtime_error("Invalid script target");
            auto* entry=liveEntry(object->entity); if (!runnable(entry)) { B::result(g,false); return; }
            B::result(g,execute(*entry,namedCallback(*entry,B::read<std::string>(g))));
        });
        checked(engine->SetDefaultNamespace("Physics"));
        components.global("bool checkBox(const Vector3 &in center, const Vector3 &in size)",[this](asIScriptGeneric* g) {
            auto center=B::read<Vec3>(g),size=B::read<Vec3>(g,1);
            if (!valid(center) || !valid(size) || size.x<=0 || size.y<=0 || size.z<=0) throw std::runtime_error("Invalid box query");
            if (!world || !services.checkBox) throw std::runtime_error("Physics service unavailable"); B::result(g,services.checkBox(center,size));
        });
        components.global("bool raycast(const Vector3 &in origin, const Vector3 &in direction, float distance, RayHit@ &out hit, uint mask = 0xffffffff, bool triggers = true, GameObject@ ignored = null)",[this](asIScriptGeneric* g) {
            auto** output=static_cast<ScriptRayHit**>(g->GetArgAddress(3)); *output=nullptr;
            auto* ignored=static_cast<Object*>(g->GetArgObject(6));
            if (ignored && ignored->world!=world) throw std::runtime_error("Ignored object belongs to another world");
            auto hits=query(B::read<Vec3>(g),B::read<Vec3>(g,1),B::read<float>(g,2),0,B::read<unsigned>(g,4),B::read<bool>(g,5),ignored?ignored->entity:Entity{},0);
            if (!hits.empty()) *output=new ScriptRayHit{1,world,hits.front()};
            B::result(g,!hits.empty());
        });
        components.global("bool sphereCast(const Vector3 &in origin, const Vector3 &in direction, float distance, float radius, RayHit@ &out hit, uint mask = 0xffffffff, bool triggers = true, GameObject@ ignored = null)",[this](asIScriptGeneric* g) {
            auto** output=static_cast<ScriptRayHit**>(g->GetArgAddress(4)); *output=nullptr;
            auto* ignored=static_cast<Object*>(g->GetArgObject(7));
            if (ignored && ignored->world!=world) throw std::runtime_error("Ignored object belongs to another world");
            auto hits=query(B::read<Vec3>(g),B::read<Vec3>(g,1),B::read<float>(g,2),B::read<float>(g,3),B::read<unsigned>(g,5),B::read<bool>(g,6),ignored?ignored->entity:Entity{},0);
            if (!hits.empty()) *output=new ScriptRayHit{1,world,hits.front()};
            B::result(g,!hits.empty());
        });
        auto arrayResult=[this](asIScriptGeneric* g,const std::vector<RayHit>& hits) {
            auto* array=CScriptArray::Create(engine->GetTypeInfoByDecl("array<RayHit@>"),asUINT(hits.size()));
            if (!array) throw std::runtime_error("Cannot allocate query results");
            for (asUINT i=0;i<hits.size();++i) {
                auto* hit=new ScriptRayHit{1,world,hits[i]}; array->SetValue(i,&hit);
                if (!--hit->references) delete hit;
            }
            g->SetReturnAddress(array);
        };
        components.global("array<RayHit@>@ raycastAll(const Vector3 &in origin, const Vector3 &in direction, float distance, uint mask = 0xffffffff, bool triggers = true, GameObject@ ignored = null)",[this,arrayResult](asIScriptGeneric* g) {
            auto* ignored=static_cast<Object*>(g->GetArgObject(5));
            if (ignored && ignored->world!=world) throw std::runtime_error("Ignored object belongs to another world");
            arrayResult(g,query(B::read<Vec3>(g),B::read<Vec3>(g,1),B::read<float>(g,2),0,B::read<unsigned>(g,3),B::read<bool>(g,4),ignored?ignored->entity:Entity{},2));
        });
        components.global("array<RayHit@>@ overlapSphere(const Vector3 &in origin, float radius, uint mask = 0xffffffff, bool triggers = true, GameObject@ ignored = null)",[this,arrayResult](asIScriptGeneric* g) {
            auto* ignored=static_cast<Object*>(g->GetArgObject(4));
            if (ignored && ignored->world!=world) throw std::runtime_error("Ignored object belongs to another world");
            arrayResult(g,query(B::read<Vec3>(g),{},1,B::read<float>(g,1),B::read<unsigned>(g,2),B::read<bool>(g,3),ignored?ignored->entity:Entity{},1));
        });
        checked(engine->SetDefaultNamespace("Scene"));
        components.global("GameObject@ find(const string &in name)",[this](asIScriptGeneric* g) {
            const auto& name=*static_cast<std::string*>(g->GetArgObject(0)); Entity found{};
            if (!world) throw std::runtime_error("No playing world");
            if (name.size()>1024) throw std::runtime_error("Object name too long");
            world->each<ObjectName>([&](Entity e,const ObjectName& n) { if (found==Entity{} && n.value==name && !scheduled(e)) found=e; });
            g->SetReturnAddress(world->alive(found)?new Object{1,world,found}:nullptr);
        });
        components.global("GameObject@ create(const string &in name)",[this](asIScriptGeneric* g) {
            if (!sceneAllowed()) return;
            auto name=B::read<std::string>(g);
            if (name.size()>1024 || name.find('\0')!=std::string::npos || world->entities().size()>=10000) throw std::runtime_error("Invalid name or scene object limit reached");
            auto e=world->create(); world->add(e,Transform{}); world->add(e,ObjectName{name});
            g->SetReturnAddress(new Object{1,world,e});
        });
        components.global("GameObject@ spawnPrefab(const string &in path, const Vector3 &in position, const Vector3 &in euler)",[this](asIScriptGeneric* g) {
            if (!sceneAllowed()) return;
            auto path=B::read<std::string>(g); auto position=B::read<Vec3>(g,1), euler=B::read<Vec3>(g,2);
            if (!B::inRange(path,0,0) || std::filesystem::path(path).extension()!=".prefab" || !valid(position) || !valid(euler)) throw std::runtime_error("Invalid prefab path/pose");
            if (!services.spawnPrefab) throw std::runtime_error("Prefab service unavailable");
            auto e=services.spawnPrefab(path,position,euler);
            g->SetReturnAddress(world->alive(e)?new Object{1,world,e}:nullptr);
        });
        checked(engine->SetDefaultNamespace("Levels"));
        components.global("string current()",[this](asIScriptGeneric* g) { if (!services.currentLevel) throw std::runtime_error("Level service unavailable"); B::result(g,services.currentLevel()); });
        components.global("bool busy()",[this](asIScriptGeneric* g) { B::result(g,services.levelBusy && services.levelBusy()); });
        components.global("bool load(const string &in name)",[this](asIScriptGeneric* g) {
            if (!sceneAllowed()) return; auto name=B::read<std::string>(g);
            if (name.size()>128 || name.find_first_of("/\\:\0",0,4)!=std::string::npos) throw std::runtime_error("Invalid level name");
            if (!services.levelRequest) throw std::runtime_error("Level service unavailable"); B::result(g,services.levelRequest(name,0));
        });
        components.global("bool next()",[this](asIScriptGeneric* g) { if (sceneAllowed()) { if (!services.levelRequest) throw std::runtime_error("Level service unavailable"); B::result(g,services.levelRequest({},1)); } });
        components.global("bool previous()",[this](asIScriptGeneric* g) { if (sceneAllowed()) { if (!services.levelRequest) throw std::runtime_error("Level service unavailable"); B::result(g,services.levelRequest({},2)); } });
        checked(engine->SetDefaultNamespace(""));
        components.method("GameObject","GameObject@ clone() const",[this](asIScriptGeneric* g) {
            if (!sceneAllowed()) return; auto* o=static_cast<Object*>(g->GetObject());
            if (!o->alive() || o->world!=world || !services.clone) throw std::runtime_error("Invalid clone source or unavailable service");
            auto e=services.clone(o->entity); g->SetReturnAddress(world->alive(e)?new Object{1,world,e}:nullptr);
        });
        components.method("GameObject","void destroy(float delay = 0)",[this](asIScriptGeneric* g) {
            if (!sceneAllowed()) return; auto* o=static_cast<Object*>(g->GetObject()); auto delay=B::read<float>(g);
            if (!std::isfinite(delay) || delay<0 || delay>86400 || o->world!=world) throw std::runtime_error("Invalid destruction request");
            if (!o->alive()) return;
            if (delay==0) { if (pendingDestroy.size()>=128) throw std::runtime_error("Destroy queue full"); pendingDestroy.push_back(o->entity); }
            else { if (timers.size()>=256) throw std::runtime_error("Destroy timer limit reached"); timers.emplace_back(o->entity,delay); }
        });
        components.method("GameObject","bool setParent(GameObject@ parent)",[this](asIScriptGeneric* g) {
            if (!sceneAllowed()) return; auto* o=static_cast<Object*>(g->GetObject()); auto* p=static_cast<Object*>(g->GetArgObject(0));
            if (o->world!=world || (p && (p->world!=world || !p->alive()))) throw std::runtime_error("Invalid parent");
            B::result(g,::setParent(*world,o->entity,p?p->entity:Entity{}));
        });
    }
