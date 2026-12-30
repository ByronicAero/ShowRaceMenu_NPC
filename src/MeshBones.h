#pragma once

// MeshBones - some feet and shoes bring bone values in their mesh: the bent legs of a bird or bat race, the height of high heels. RaceMenu puts
// them on the skeleton with the mesh and takes them off again only for the sex the actor has at that moment, so after a race + sex change they
// stayed on the next body (feet pointing down, body lifted) until the game was started again.
namespace MeshBones
{
    // Any thread: a race / sex change was just made on a_actor. For the next seconds, while the new body comes, every such value that no mesh
    // on the actor brings is taken off and its bone drawn again. Those of what it wears stay.
    void Watch(RE::Actor* a_actor);
}
