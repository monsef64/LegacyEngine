-- First add Player in Project > Tags, then attach this Script.
function onStart()
    self:setTag("Player")
    print(self:getTag())
    if self:compareTag("Player") then
        print("This object is a Player")
    end
    self.tag = "Untagged" -- property form is supported too
end
