float speed=2;
bool queried=false;
void Awake() { print("field="+speed); Events::subscribe("ping","Ping"); }
void Start() { print("start"); Tasks::after(.01f,"Later"); Tasks::wait(.03f); print("resumed"); Events::emit("ping"); }
void Later() { print("later"); }
void Ping() { print("ping"); }
void Hit() { print("called"); }
void Update(float dt) {
 if (queried) return; queried=true;
 GameObject@ created=Scene::create("Spawned");
 print("found="+(Scene::find("Spawned") !is null)); created.destroy(.02f);
 RayHit@ hit; bool found=Physics::raycast(Vector3(),Vector3(0,0,-1),10,@hit);
 print("ray="+found+" distance="+hit.distance);
 array<RayHit@>@ hits=Physics::raycastAll(Vector3(),Vector3(0,0,-1),10);
 print("hits="+hits.length());
 self.call("Hit");
 Scene::find("Receiver").call("Activate");
 GameObject@ copy=Scene::find("Receiver").clone(); copy.destroy(.02f);
 @hit=null;
 bool miss=Physics::raycast(Vector3(1,0,0),Vector3(0,0,-1),10,@hit);
 print("miss="+miss+" null="+(hit is null));
 SaveData::set("score","42"); print("saved="+SaveData::get("score"));
}
void CollisionEnter(GameObject@ other) { print("collision"); }
void TriggerExit(GameObject@ other) { print("trigger-exit"); }
void MouseEnter() { print("mouse-enter"); }
void MouseDown() { print("mouse-down"); }
void MouseExit() { print("mouse-exit"); }
void AudioStarted() { print("audio-started"); }
void Destroy() { print("destroy"); }
