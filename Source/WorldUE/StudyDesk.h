#pragma once

class AActor;
class USceneComponent;

// Call after the existing room meshes have been registered.
void InstallStudyDesk(AActor* Room,USceneComponent* Root,bool Old);
